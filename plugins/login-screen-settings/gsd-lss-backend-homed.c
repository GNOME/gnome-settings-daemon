/* -*- Mode: C; tab-width: 8; indent-tabs-mode: nil; c-basic-offset: 2 -*-
 *
 * SPDX-FileCopyrightText: 2026 Red Hat, Inc.
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "config.h"

#include "gsd-lss-backend-homed.h"

#include "gsd-lss-source-file.h"
#include "gsd-lss-source-gsettings.h"

#define HOMED_BUS_NAME      "org.freedesktop.home1"
#define HOMED_MANAGER_PATH  "/org/freedesktop/home1"
#define HOMED_MANAGER_IFACE "org.freedesktop.home1.Manager"

struct _GsdLssBackendHomed
{
  GsdLssBackend parent_instance;

  uid_t uid;
  GDBusProxy *proxy;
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
gsd_lss_backend_homed_supports_source (GsdLssBackend *backend,
                                       GsdLssSource  *source)
{
  for (guint i = 0; i < G_N_ELEMENTS (names); i++)
    {
      if (g_type_is_a (G_OBJECT_TYPE (source), names[i].type ()))
        {
          return TRUE;
        }
    }

  return FALSE;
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
gsd_lss_backend_homed_class_init (GsdLssBackendHomedClass *klass)
{
  GObjectClass *object_class = G_OBJECT_CLASS (klass);
  GsdLssBackendClass *backend_class = GSD_LSS_BACKEND_CLASS (klass);

  object_class->dispose = gsd_lss_backend_homed_dispose;
  backend_class->supports_source = gsd_lss_backend_homed_supports_source;
}

static void
gsd_lss_backend_homed_init (GsdLssBackendHomed *self)
{
}
