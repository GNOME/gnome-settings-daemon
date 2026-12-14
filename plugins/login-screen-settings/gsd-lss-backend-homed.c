/* -*- Mode: C; tab-width: 8; indent-tabs-mode: nil; c-basic-offset: 2 -*-
 *
 * SPDX-FileCopyrightText: 2026 Red Hat, Inc.
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "config.h"

#include <errno.h>
#include <gio/gfiledescriptorbased.h>
#include <gio/gunixfdlist.h>
#include <gio/gunixoutputstream.h>
#include <glib/gstdio.h>
#include <json-glib/json-glib.h>
#include <string.h>
#if HAVE_MEMFD_CREATE
#include <sys/mman.h>
#endif
#include <systemd/sd-id128.h>
#include <unistd.h>

#include "gsd-lss-backend-homed.h"

#include "gsd-lss-source-file.h"
#include "gsd-lss-source-gsettings.h"

#define HOMED_BUS_NAME      "org.freedesktop.home1"
#define HOMED_MANAGER_PATH  "/org/freedesktop/home1"
#define HOMED_MANAGER_IFACE "org.freedesktop.home1.Manager"

/* UpdateHomeEx() flag, not exposed by the libsystemd headers. */
#define HOMED_UPDATE_OFFLINE (G_GUINT64_CONSTANT (1) << 0)

struct _GsdLssBackendHomed
{
  GsdLssBackend parent_instance;

  uid_t uid;
  GDBusProxy *proxy;
  GMutex publish_lock;
  GHashTable *published;
};

G_DEFINE_TYPE (GsdLssBackendHomed, gsd_lss_backend_homed, GSD_TYPE_LSS_BACKEND)

static const struct
{
  GType (*type) (void);
  const char *filename;
  gboolean raw;
} names[] = {
  { gsd_lss_source_user_get_type,     "gsd-lss-user-settings",  FALSE },
  { gsd_lss_source_merge_get_type,    "gsd-lss-merge-settings", FALSE },
  { gsd_lss_source_monitors_get_type, "gsd-lss-monitors.xml",   TRUE  },
};

typedef struct
{
  const char *filename;
  GVariant *payload;
  gboolean raw;
} PublishData;

static void
publish_data_free (PublishData *data)
{
  g_variant_unref (data->payload);
  g_free (data);
}

static const char *
get_blob_name (GsdLssSource *source,
               gboolean     *raw)
{
  for (size_t i = 0; i < G_N_ELEMENTS (names); i++)
    {
      if (g_type_is_a (G_OBJECT_TYPE (source), names[i].type ()))
        {
          if (raw != NULL)
            *raw = names[i].raw;
          return names[i].filename;
        }
    }

  return NULL;
}

static JsonObject *
get_object_member (JsonObject  *object,
                   const char  *name,
                   GError     **error)
{
  JsonNode *node = json_object_get_member (object, name);

  if (node == NULL || !JSON_NODE_HOLDS_OBJECT (node))
    {
      g_set_error (error, G_IO_ERROR, G_IO_ERROR_INVALID_DATA,
                   "Homed record member '%s' is not an object", name);
      return NULL;
    }

  return json_node_get_object (node);
}

static const char *
get_string_member (JsonObject  *object,
                   const char  *name,
                   GError     **error)
{
  JsonNode *node = json_object_get_member (object, name);

  if (node == NULL || json_node_get_value_type (node) != G_TYPE_STRING)
    {
      g_set_error (error, G_IO_ERROR, G_IO_ERROR_INVALID_DATA,
                   "Homed record member '%s' is not a string", name);
      return NULL;
    }

  return json_node_get_string (node);
}

static char *
get_blob_directory (JsonNode  *root,
                    GError   **error)
{
  JsonObject *record;
  JsonObject *binding;
  const char *blob_directory;
  sd_id128_t machine_id;
  char machine_id_string[SD_ID128_STRING_MAX];
  int ret;

  ret = sd_id128_get_machine (&machine_id);
  if (ret < 0)
    {
      g_set_error (error, G_IO_ERROR, g_io_error_from_errno (-ret),
                   "Cannot get the machine ID: %s", g_strerror (-ret));
      return NULL;
    }

  sd_id128_to_string (machine_id, machine_id_string);

  /* Binding metadata is indexed by the current machine ID. */
  record = json_node_get_object (root);
  binding = get_object_member (record, "binding", error);
  if (binding == NULL)
    return NULL;

  binding = get_object_member (binding, machine_id_string, error);
  if (binding == NULL)
    return NULL;

  blob_directory = get_string_member (binding, "blobDirectory", error);
  if (blob_directory == NULL)
    return NULL;

  if (!g_path_is_absolute (blob_directory))
    {
      g_set_error_literal (error, G_IO_ERROR, G_IO_ERROR_INVALID_DATA,
                           "The homed blob directory is not an absolute path");
      return NULL;
    }

  return g_strdup (blob_directory);
}

static JsonNode *
get_json_record (GsdLssBackendHomed  *self,
                 GCancellable        *cancellable,
                 GError             **error)
{
  g_autoptr(GVariant) reply = NULL;
  g_autoptr(JsonParser) parser = NULL;
  const char *json;
  const char *path;
  gboolean incomplete;
  JsonNode *root;

  reply = g_dbus_proxy_call_sync (self->proxy,
                                  "GetUserRecordByUID",
                                  g_variant_new ("(u)", (uint32_t) self->uid),
                                  G_DBUS_CALL_FLAGS_NONE,
                                  -1,
                                  cancellable,
                                  error);
  if (reply == NULL)
    return NULL;

  if (!g_variant_is_of_type (reply, G_VARIANT_TYPE ("(sbo)")))
    {
      g_set_error_literal (error, G_IO_ERROR, G_IO_ERROR_INVALID_DATA,
                           "Unexpected reply to GetUserRecordByUID");
      return NULL;
    }

  g_variant_get (reply, "(&sb&o)", &json, &incomplete, &path);
  if (incomplete)
    {
      g_set_error_literal (error, G_IO_ERROR, G_IO_ERROR_PERMISSION_DENIED,
                           "Homed returned an incomplete user record");
      return NULL;
    }

  parser = json_parser_new ();
  if (!json_parser_load_from_data (parser, json, -1, error))
    return NULL;

  root = json_parser_get_root (parser);
  if (root == NULL || !JSON_NODE_HOLDS_OBJECT (root))
    {
      g_set_error_literal (error, G_IO_ERROR, G_IO_ERROR_INVALID_DATA,
                           "The homed user record is not a JSON object");
      return NULL;
    }

  return json_node_copy (root);
}

static char *
prepare_json (JsonNode *root)
{
  g_autoptr(JsonGenerator) generator = NULL;
  JsonObject *record;
  const char * const stripped[] = {
    "signature", "binding", "status", "blobManifest", "secret"
  };

  record = json_node_get_object (root);

  /* Drop homed-managed metadata and signatures invalidated by this update */
  for (size_t i = 0; i < G_N_ELEMENTS (stripped); i++)
    json_object_remove_member (record, stripped[i]);

  json_object_set_int_member (record, "lastChangeUSec", g_get_real_time ());

  generator = json_generator_new ();
  json_generator_set_root (generator, root);

  return json_generator_to_data (generator, NULL);
}

static void
on_record_ready (GObject      *object,
                 GAsyncResult *result,
                 gpointer      user_data)
{
  g_autoptr(GTask) task = user_data;
  GsdLssBackendHomed *self = g_task_get_task_data (task);
  g_autoptr(GVariant) reply = NULL;
  g_autoptr(GError) error = NULL;

  reply = g_dbus_proxy_call_finish (G_DBUS_PROXY (object), result, &error);
  if (reply == NULL)
    {
      g_task_return_error (task, g_steal_pointer (&error));
      return;
    }

  if (!g_variant_is_of_type (reply, G_VARIANT_TYPE ("(sbo)")))
    {
      g_task_return_new_error (task, G_IO_ERROR, G_IO_ERROR_INVALID_DATA,
                               "Unexpected reply to GetUserRecordByUID");
      return;
    }

  g_task_return_pointer (task, g_object_ref (self), g_object_unref);
}

static gboolean
append_blob (GVariantBuilder  *blobs,
             GUnixFDList      *fds,
             const char       *filename,
             int               fd,
             GError          **error)
{
  int index;

  index = g_unix_fd_list_append (fds, fd, error);
  if (index < 0)
    return FALSE;

  g_variant_builder_add (blobs, "{sh}", filename, index);

  return TRUE;
}

static int
create_blob_fd (const char  *name,
                GError     **error)
{
  g_autofd int fd = -1;
  g_autofree char *path = NULL;

#if HAVE_MEMFD_CREATE
  fd = memfd_create (name, MFD_CLOEXEC);
  if (fd >= 0)
    return g_steal_fd (&fd);
#endif

  /* Unlink immediately: only the open fd should keep the payload alive. */
  fd = g_file_open_tmp ("gsd-lss-XXXXXX", &path, error);
  if (fd < 0)
    return -1;

  if (g_unlink (path) < 0)
    {
      g_set_error (error, G_IO_ERROR, g_io_error_from_errno (errno),
                   "Cannot unlink temporary homed blob: %s", g_strerror (errno));
      return -1;
    }

  return g_steal_fd (&fd);
}

static gboolean
append_existing_blobs (GVariantBuilder  *blobs,
                       GUnixFDList      *fds,
                       const char       *blob_directory,
                       const char       *replaced_filename,
                       GCancellable     *cancellable,
                       GError          **error)
{
  g_autoptr(GFile) directory = NULL;
  g_autoptr(GFileEnumerator) enumerator = NULL;
  g_autoptr(GError) local_error = NULL;

  directory = g_file_new_for_path (blob_directory);
  enumerator = g_file_enumerate_children (directory,
                                          G_FILE_ATTRIBUTE_STANDARD_NAME ","
                                          G_FILE_ATTRIBUTE_STANDARD_TYPE,
                                          G_FILE_QUERY_INFO_NOFOLLOW_SYMLINKS,
                                          cancellable,
                                          &local_error);
  if (enumerator == NULL)
    {
      if (g_error_matches (local_error, G_IO_ERROR, G_IO_ERROR_NOT_FOUND))
        return TRUE;

      g_propagate_error (error, g_steal_pointer (&local_error));
      return FALSE;
    }

  while (TRUE)
    {
      GFileInfo *info;
      GFile *file;
      const char *name;
      g_autoptr(GFileInputStream) input = NULL;

      if (!g_file_enumerator_iterate (enumerator, &info, &file, cancellable, error))
        return FALSE;

      if (info == NULL)
        return TRUE;

      name = g_file_info_get_name (info);
      if (g_str_equal (name, replaced_filename))
        continue;

      /* Never silently omit an entry: that would delete it in homed. */
      if (g_file_info_get_file_type (info) != G_FILE_TYPE_REGULAR)
        {
          g_set_error (error, G_IO_ERROR, G_IO_ERROR_INVALID_DATA,
                       "Homed blob '%s' is not a regular file", name);
          return FALSE;
        }

      input = g_file_read (file, cancellable, error);
      if (input == NULL)
        return FALSE;

      if (!append_blob (blobs, fds, name,
                        g_file_descriptor_based_get_fd (G_FILE_DESCRIPTOR_BASED (input)),
                        error))
        return FALSE;
    }
}

static gboolean
append_payload_blob (GVariantBuilder  *blobs,
                     GUnixFDList      *fds,
                     PublishData      *data,
                     GCancellable     *cancellable,
                     GError          **error)
{
  g_autoptr(GOutputStream) stream = NULL;
  g_autofree char *text = NULL;
  g_autofd int fd = -1;
  const char *contents;
  gsize length;

  if (data->raw)
    contents = g_variant_get_fixed_array (data->payload, &length, 1);
  else
    {
      text = g_variant_print (data->payload, TRUE);
      contents = text;
      length = strlen (text);
    }

  fd = create_blob_fd (data->filename, error);
  if (fd < 0)
    return FALSE;

  stream = g_unix_output_stream_new (fd, FALSE);
  if (length > 0 &&
      !g_output_stream_write_all (stream, contents, length, NULL, cancellable, error))
    return FALSE;

  if (lseek (fd, 0, SEEK_SET) < 0)
    {
      g_set_error (error, G_IO_ERROR, g_io_error_from_errno (errno),
                   "Cannot rewind homed blob: %s", g_strerror (errno));
      return FALSE;
    }

  return append_blob (blobs, fds, data->filename, fd, error);
}

static GVariant *
prepare_blobs (const char    *blob_directory,
               PublishData   *data,
               GUnixFDList   *fds,
               GCancellable  *cancellable,
               GError       **error)
{
  g_auto(GVariantBuilder) blobs =
    G_VARIANT_BUILDER_INIT (G_VARIANT_TYPE ("a{sh}"));

  if (!append_existing_blobs (&blobs, fds, blob_directory,
                              data->filename, cancellable, error))
    {
      return NULL;
    }

  if (!append_payload_blob (&blobs, fds, data, cancellable, error))
    return NULL;

  return g_variant_ref_sink (g_variant_builder_end (&blobs));
}

static void
publish_in_thread (GTask        *task,
                   gpointer      source_object,
                   gpointer      task_data,
                   GCancellable *cancellable)
{
  GsdLssBackendHomed *self = source_object;
  PublishData *data = task_data;
  g_autoptr(GMutexLocker) locker = NULL;
  g_autoptr(GVariant) reply = NULL;
  g_autoptr(GVariant) blobs = NULL;
  g_autoptr(GUnixFDList) fds = NULL;
  g_autoptr(JsonNode) root = NULL;
  g_autofree char *json = NULL;
  g_autofree char *blob_directory = NULL;
  g_autoptr(GError) error = NULL;
  GVariant *published;

  /* UpdateHomeEx replaces the entire blob directory. Hold the lock from the
   * record read until the update completes, including when cancelled. */
  locker = g_mutex_locker_new (&self->publish_lock);
  if (g_task_return_error_if_cancelled (task))
    return;

  published = g_hash_table_lookup (self->published, data->filename);
  if (published != NULL && g_variant_equal (published, data->payload))
    {
      g_task_return_boolean (task, TRUE);
      return;
    }

  root = get_json_record (self, cancellable, &error);
  if (root == NULL)
    {
      g_task_return_error (task, g_steal_pointer (&error));
      return;
    }

  blob_directory = get_blob_directory (root, &error);
  if (blob_directory == NULL)
    {
      g_task_return_error (task, g_steal_pointer (&error));
      return;
    }

  json = prepare_json (root);

  fds = g_unix_fd_list_new ();
  blobs = prepare_blobs (blob_directory, data, fds, cancellable, &error);
  if (blobs == NULL ||
      g_cancellable_set_error_if_cancelled (cancellable, &error))
    {
      g_task_return_error (task, g_steal_pointer (&error));
      return;
    }

  /* Forget the previous payload before writing. If this update fails, the next
   * publish must try again, even if it matches the previously stored payload. */
  g_hash_table_remove (self->published, data->filename);

  /* Cancellation or timeout only ends the local wait, not the remote update.
   * Wait for the reply while holding publish_lock before allowing another update. */
  reply = g_dbus_proxy_call_with_unix_fd_list_sync (self->proxy,
                                                    "UpdateHomeEx",
                                                    g_variant_new ("(s@a{sh}t)",
                                                                   json,
                                                                   g_steal_pointer (&blobs),
                                                                   HOMED_UPDATE_OFFLINE),
                                                    G_DBUS_CALL_FLAGS_NONE,
                                                    -1,
                                                    fds,
                                                    NULL,
                                                    NULL,
                                                    &error);
  if (reply == NULL)
    {
      g_task_return_error (task, g_steal_pointer (&error));
      return;
    }

  g_hash_table_replace (self->published,
                        g_strdup (data->filename),
                        g_variant_ref (data->payload));
  g_task_return_boolean (task, TRUE);
}

static void
gsd_lss_backend_homed_publish_async (GsdLssBackend       *backend,
                                     GsdLssSource        *source,
                                     GCancellable        *cancellable,
                                     GAsyncReadyCallback  callback,
                                     gpointer             user_data)
{
  GsdLssBackendHomed *self = GSD_LSS_BACKEND_HOMED (backend);
  g_autoptr(GTask) task = NULL;
  gboolean raw = FALSE;
  const char *filename = get_blob_name (source, &raw);
  PublishData *data;

  task = g_task_new (self, cancellable, callback, user_data);
  g_task_set_source_tag (task, gsd_lss_backend_homed_publish_async);
  if (g_task_return_error_if_cancelled (task))
    return;

  g_assert (filename != NULL);
  data = g_new0 (PublishData, 1);
  data->filename = filename;
  data->raw = raw;
  data->payload = gsd_lss_source_collect (source);
  g_task_set_task_data (task, data, (GDestroyNotify) publish_data_free);
  g_task_run_in_thread (task, publish_in_thread);
}

static gboolean
gsd_lss_backend_homed_supports_source (GsdLssBackend *backend,
                                       GsdLssSource  *source)
{
  return get_blob_name (source, NULL) != NULL;
}

static gboolean
gsd_lss_backend_homed_publish_finish (GsdLssBackend  *backend,
                                      GAsyncResult   *result,
                                      GError        **error)
{
  g_return_val_if_fail (g_task_is_valid (result, backend), FALSE);
  g_return_val_if_fail (g_async_result_is_tagged (result,
                        gsd_lss_backend_homed_publish_async), FALSE);

  return g_task_propagate_boolean (G_TASK (result), error);
}

static void
on_proxy_ready (GObject      *object,
                GAsyncResult *result,
                gpointer      user_data)
{
  g_autoptr(GTask) task = user_data;
  GsdLssBackendHomed *self = g_task_get_task_data (task);
  g_autoptr(GError) error = NULL;
  GCancellable *cancellable;

  self->proxy = g_dbus_proxy_new_for_bus_finish (result, &error);
  if (self->proxy == NULL)
    {
      g_task_return_error (task, g_steal_pointer (&error));
      return;
    }

  if (g_task_return_error_if_cancelled (task))
    return;

  cancellable = g_task_get_cancellable (task);
  g_dbus_proxy_call (self->proxy,
                     "GetUserRecordByUID",
                     g_variant_new ("(u)", (uint32_t) self->uid),
                     G_DBUS_CALL_FLAGS_NONE,
                     -1,
                     cancellable,
                     on_record_ready,
                     g_steal_pointer (&task));
}

/**
 * gsd_lss_backend_homed_new_for_uid_async:
 * @uid: user whose login screen settings are to be stored
 * @cancellable: (nullable): optional cancellation of construction
 * @callback: (nullable): callback invoked when construction completes
 * @user_data: data for @callback
 *
 * Creates a homed backend if GetUserRecordByUID() confirms that homed manages
 * the user. Only the proxy and UID are retained; record metadata is read when
 * publishing.
 */
void
gsd_lss_backend_homed_new_for_uid_async (uid_t                uid,
                                        GCancellable        *cancellable,
                                        GAsyncReadyCallback  callback,
                                        gpointer             user_data)
{
  g_autoptr(GTask) task = NULL;
  GsdLssBackendHomed *self;

  g_return_if_fail (cancellable == NULL || G_IS_CANCELLABLE (cancellable));

  task = g_task_new (NULL, cancellable, callback, user_data);
  g_task_set_source_tag (task, gsd_lss_backend_homed_new_for_uid_async);

  if (g_task_return_error_if_cancelled (task))
    return;

  self = g_object_new (GSD_TYPE_LSS_BACKEND_HOMED, NULL);
  self->uid = uid;
  g_task_set_task_data (task, self, g_object_unref);

  g_dbus_proxy_new_for_bus (G_BUS_TYPE_SYSTEM,
                            G_DBUS_PROXY_FLAGS_DO_NOT_LOAD_PROPERTIES |
                            G_DBUS_PROXY_FLAGS_DO_NOT_CONNECT_SIGNALS,
                            NULL,
                            HOMED_BUS_NAME,
                            HOMED_MANAGER_PATH,
                            HOMED_MANAGER_IFACE,
                            cancellable,
                            on_proxy_ready,
                            g_steal_pointer (&task));
}

/**
 * gsd_lss_backend_homed_new_for_uid_finish:
 * @result: result of gsd_lss_backend_homed_new_for_uid_async()
 * @error: return location for an error
 *
 * Returns: (transfer full): the backend, or %NULL on error or cancellation
 */
GsdLssBackendHomed *
gsd_lss_backend_homed_new_for_uid_finish (GAsyncResult  *result,
                                         GError       **error)
{
  g_return_val_if_fail (g_task_is_valid (result, NULL), NULL);
  g_return_val_if_fail (g_async_result_is_tagged (result,
                        gsd_lss_backend_homed_new_for_uid_async), NULL);
  g_return_val_if_fail (error == NULL || *error == NULL, NULL);

  return g_task_propagate_pointer (G_TASK (result), error);
}

static void
gsd_lss_backend_homed_dispose (GObject *object)
{
  GsdLssBackendHomed *self = GSD_LSS_BACKEND_HOMED (object);

  g_clear_object (&self->proxy);

  G_OBJECT_CLASS (gsd_lss_backend_homed_parent_class)->dispose (object);
}

static void
gsd_lss_backend_homed_finalize (GObject *object)
{
  GsdLssBackendHomed *self = GSD_LSS_BACKEND_HOMED (object);

  g_clear_pointer (&self->published, g_hash_table_unref);
  g_mutex_clear (&self->publish_lock);

  G_OBJECT_CLASS (gsd_lss_backend_homed_parent_class)->finalize (object);
}

static void
gsd_lss_backend_homed_class_init (GsdLssBackendHomedClass *klass)
{
  GObjectClass *object_class = G_OBJECT_CLASS (klass);
  GsdLssBackendClass *backend_class = GSD_LSS_BACKEND_CLASS (klass);

  object_class->dispose = gsd_lss_backend_homed_dispose;
  object_class->finalize = gsd_lss_backend_homed_finalize;
  backend_class->supports_source = gsd_lss_backend_homed_supports_source;
  backend_class->publish_async = gsd_lss_backend_homed_publish_async;
  backend_class->publish_finish = gsd_lss_backend_homed_publish_finish;
}

static void
gsd_lss_backend_homed_init (GsdLssBackendHomed *self)
{
  g_mutex_init (&self->publish_lock);

  /* Remember the last successfully written payload by blob filename, so sources
   * writing the same file agree on whether its contents have changed. */
  self->published = g_hash_table_new_full (g_str_hash, g_str_equal,
                                           g_free, (GDestroyNotify) g_variant_unref);
}
