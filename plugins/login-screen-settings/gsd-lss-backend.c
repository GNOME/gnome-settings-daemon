/* -*- Mode: C; tab-width: 8; indent-tabs-mode: nil; c-basic-offset: 2 -*-
 *
 * SPDX-FileCopyrightText: 2026 Red Hat, Inc.
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "config.h"

#include "gsd-lss-backend.h"

#include "gsd-lss-backend-accounts-service.h"
#if HAVE_HOMED
#include "gsd-lss-backend-homed.h"
#endif

/**
 * GsdLssBackend:
 *
 * Abstract per-user storage for login screen settings. Subclasses collect
 * source snapshots and implement their storage and encoding.
 *
 * Writes of the same source type are serialized, keeping only the newest
 * pending source. Different source types are independent.
 */
typedef struct
{
  GHashTable *source_publications;
} GsdLssBackendPrivate;

G_DEFINE_ABSTRACT_TYPE_WITH_PRIVATE (GsdLssBackend, gsd_lss_backend, G_TYPE_OBJECT)

typedef struct
{
  GTask *active;
  GTask *pending;
} SourcePublications;

typedef struct
{
  GsdLssSource *source;
  GCancellable *caller_cancellable;
  gulong cancelled_id;
} PublishData;

static void
on_accounts_service_backend_ready (GObject      *object,
                                   GAsyncResult *result,
                                   gpointer      user_data)
{
  g_autoptr(GTask) task = user_data;
  g_autoptr(GsdLssBackendAccountsService) backend = NULL;
  g_autoptr(GError) error = NULL;

  backend = gsd_lss_backend_accounts_service_new_for_uid_finish (result, &error);
  if (backend == NULL)
    g_task_return_error (task, g_steal_pointer (&error));
  else
    g_task_return_pointer (task, g_steal_pointer (&backend), g_object_unref);
}

#if HAVE_HOMED
static void
on_homed_backend_ready (GObject      *object,
                        GAsyncResult *result,
                        gpointer      user_data)
{
  g_autoptr(GTask) task = user_data;
  g_autoptr(GsdLssBackendHomed) backend = NULL;
  g_autoptr(GError) error = NULL;
  g_autofree char *remote_error = NULL;
  uid_t uid = GPOINTER_TO_UINT (g_task_get_task_data (task));
  GCancellable *cancellable;

  backend = gsd_lss_backend_homed_new_for_uid_finish (result, &error);

  if (g_task_return_error_if_cancelled (task))
    return;

  if (backend != NULL)
    {
      g_task_return_pointer (task, g_steal_pointer (&backend), g_object_unref);
      return;
    }

  remote_error = g_dbus_error_get_remote_error (error);
  if (!g_error_matches (error, G_DBUS_ERROR, G_DBUS_ERROR_SERVICE_UNKNOWN) &&
      g_strcmp0 (remote_error, "org.freedesktop.home1.NoSuchHome") != 0)
    {
      g_task_return_error (task, g_steal_pointer (&error));
      return;
    }

  cancellable = g_task_get_cancellable (task);
  gsd_lss_backend_accounts_service_new_for_uid_async (uid,
                                                      cancellable,
                                                      on_accounts_service_backend_ready,
                                                      g_steal_pointer (&task));
}
#endif

/**
 * gsd_lss_backend_new_for_uid_async:
 * @uid: user whose login screen settings are to be stored
 * @cancellable: (nullable): optional cancellation of construction
 * @callback: (nullable): callback invoked when construction completes
 * @user_data: data for @callback
 *
 * Tries homed first, falling back to AccountsService only if homed reports
 * org.freedesktop.home1.NoSuchHome or org.freedesktop.DBus.Error.ServiceUnknown.
 * All other errors are propagated without trying AccountsService.
 * When built without homed support, uses AccountsService directly.
 */
void
gsd_lss_backend_new_for_uid_async (uid_t                uid,
                                   GCancellable        *cancellable,
                                   GAsyncReadyCallback  callback,
                                   gpointer             user_data)
{
  g_autoptr(GTask) task = NULL;

  g_return_if_fail (cancellable == NULL || G_IS_CANCELLABLE (cancellable));

  task = g_task_new (NULL, cancellable, callback, user_data);
  g_task_set_source_tag (task, gsd_lss_backend_new_for_uid_async);
  g_task_set_task_data (task, GUINT_TO_POINTER (uid), NULL);

  if (g_task_return_error_if_cancelled (task))
    return;

#if HAVE_HOMED
  gsd_lss_backend_homed_new_for_uid_async (uid,
                                           cancellable,
                                           on_homed_backend_ready,
                                           g_steal_pointer (&task));
#else
  gsd_lss_backend_accounts_service_new_for_uid_async (uid,
                                                      cancellable,
                                                      on_accounts_service_backend_ready,
                                                      g_steal_pointer (&task));
#endif
}

/**
 * gsd_lss_backend_new_for_uid_finish:
 * @result: result of gsd_lss_backend_new_for_uid_async()
 * @error: return location for an error
 *
 * Returns: (transfer full): the backend, or %NULL on error or cancellation
 */
GsdLssBackend *
gsd_lss_backend_new_for_uid_finish (GAsyncResult  *result,
                                    GError       **error)
{
  g_return_val_if_fail (g_task_is_valid (result, NULL), NULL);
  g_return_val_if_fail (g_async_result_is_tagged (result,
                        gsd_lss_backend_new_for_uid_async), NULL);
  g_return_val_if_fail (error == NULL || *error == NULL, NULL);

  return g_task_propagate_pointer (G_TASK (result), error);
}

static void
publish_data_free (PublishData *data)
{
  if (data->caller_cancellable != NULL)
    g_cancellable_disconnect (data->caller_cancellable, data->cancelled_id);

  g_clear_object (&data->caller_cancellable);
  g_clear_object (&data->source);
  g_free (data);
}

static void
on_caller_cancelled (GCancellable *caller_cancellable,
                     GCancellable *cancellable)
{
  g_cancellable_cancel (cancellable);
}

static void dispatch_publish (GTask              *task,
                              SourcePublications *publications);

static void
advance_publish (GTask *task)
{
  GsdLssBackend *self = g_task_get_source_object (task);
  GsdLssBackendPrivate *priv = gsd_lss_backend_get_instance_private (self);
  PublishData *data = g_task_get_task_data (task);
  SourcePublications *publications =
    g_hash_table_lookup (priv->source_publications, G_OBJECT_TYPE_NAME (data->source));
  GTask *next = g_steal_pointer (&publications->pending);

  publications->active = NULL;
  if (next != NULL)
    dispatch_publish (next, publications);
}

static void
on_publish_done (GObject      *object,
                 GAsyncResult *result,
                 gpointer      user_data)
{
  g_autoptr(GTask) task = user_data;
  GsdLssBackend *self = g_task_get_source_object (task);
  GsdLssBackendClass *klass = GSD_LSS_BACKEND_GET_CLASS (self);
  g_autoptr(GError) error = NULL;
  gboolean success;

  success = klass->publish_finish (self, result, &error);
  if (success)
    g_task_return_boolean (task, TRUE);
  else
    g_task_return_error (task, g_steal_pointer (&error));

  advance_publish (task);
}

static void
dispatch_publish (GTask              *task,
                  SourcePublications *publications)
{
  GsdLssBackend *self = g_task_get_source_object (task);
  GsdLssBackendClass *klass = GSD_LSS_BACKEND_GET_CLASS (self);
  PublishData *data = g_task_get_task_data (task);

  if (g_task_return_error_if_cancelled (task))
    {
      g_object_unref (task);
      return;
    }

  publications->active = task;
  klass->publish_async (self, data->source, g_task_get_cancellable (task),
                        on_publish_done, task);
}

/* Takes ownership of task, transferring it to pending or the completion callback. */
static void
queue_publish (GTask *task)
{
  GsdLssBackend *self = g_task_get_source_object (task);
  GsdLssBackendPrivate *priv = gsd_lss_backend_get_instance_private (self);
  PublishData *data = g_task_get_task_data (task);
  const char *source_type = G_OBJECT_TYPE_NAME (data->source);
  SourcePublications *publications =
    g_hash_table_lookup (priv->source_publications, source_type);
  g_autoptr(GTask) discarded = NULL;
  g_autoptr(GCancellable) active_cancellable = NULL;

  if (publications == NULL)
    {
      publications = g_new0 (SourcePublications, 1);
      g_hash_table_insert (priv->source_publications, g_strdup (source_type), publications);
    }

  /* If there's no active publish request, dispatch immediately. */
  if (publications->active == NULL)
    {
      dispatch_publish (task, publications);
      return;
    }

  /* There's an active request; lets supersede any pending one.
   * The active request will be cancelled.
   * Then then new pending will be dispatched */
  discarded = g_steal_pointer (&publications->pending);
  active_cancellable = g_object_ref (g_task_get_cancellable (publications->active));
  publications->pending = task;
  if (discarded != NULL)
    g_task_return_new_error (discarded, G_IO_ERROR, G_IO_ERROR_CANCELLED,
                             "Superseded by a newer publication");
  g_cancellable_cancel (active_cancellable);
}

/**
 * gsd_lss_backend_publish_async:
 * @self: the backend
 * @source: source whose full snapshot is to be published
 * @cancellable: (nullable): optional cancellation of this request
 * @callback: (nullable): callback invoked when the request completes
 * @user_data: data for @callback
 *
 * Publishes a supported source, superseding previous requests of the same type.
 * Only one request per type is dispatched at a time; only the newest pending
 * source is retained. Collection happens in the subclass at dispatch.
 * The backend and source are retained until the operation completes.
 *
 * Subclasses must implement both publish vfuncs, honour cancellation and
 * complete each request exactly once.
 */
void
gsd_lss_backend_publish_async (GsdLssBackend       *self,
                               GsdLssSource        *source,
                               GCancellable        *cancellable,
                               GAsyncReadyCallback  callback,
                               gpointer             user_data)
{
  GsdLssBackendClass *klass;
  g_autoptr(GCancellable) operation_cancellable = NULL;
  g_autoptr(GTask) task = NULL;
  PublishData *data;

  g_return_if_fail (GSD_IS_LSS_BACKEND (self));
  g_return_if_fail (GSD_IS_LSS_SOURCE (source));
  g_return_if_fail (cancellable == NULL || G_IS_CANCELLABLE (cancellable));

  klass = GSD_LSS_BACKEND_GET_CLASS (self);
  g_return_if_fail (klass->supports_source != NULL);
  g_return_if_fail (klass->publish_async != NULL);
  g_return_if_fail (klass->publish_finish != NULL);

  operation_cancellable = g_cancellable_new ();
  task = g_task_new (self, operation_cancellable, callback, user_data);
  g_task_set_source_tag (task, gsd_lss_backend_publish_async);

  data = g_new0 (PublishData, 1);
  data->source = g_object_ref (source);
  g_task_set_task_data (task, data, (GDestroyNotify) publish_data_free);

  if (cancellable != NULL)
    {
      data->caller_cancellable = g_object_ref (cancellable);
      data->cancelled_id =
        g_cancellable_connect (cancellable,
                               G_CALLBACK (on_caller_cancelled),
                               g_object_ref (operation_cancellable),
                               g_object_unref);
    }

  /* An already-cancelled request must not supersede an active one. */
  if (g_task_return_error_if_cancelled (task))
    return;

  if (!klass->supports_source (self, source))
    {
      g_task_return_new_error (task, G_IO_ERROR, G_IO_ERROR_NOT_SUPPORTED,
                               "Unsupported login screen settings source: %s",
                               G_OBJECT_TYPE_NAME (source));
      return;
    }

  queue_publish (g_steal_pointer (&task));
}

/**
 * gsd_lss_backend_publish_finish:
 * @self: the backend
 * @result: result of gsd_lss_backend_publish_async()
 * @error: return location for an error
 *
 * Returns: %TRUE if publishing succeeded, %FALSE on error or cancellation
 */
gboolean
gsd_lss_backend_publish_finish (GsdLssBackend  *self,
                                GAsyncResult   *result,
                                GError        **error)
{
  g_return_val_if_fail (GSD_IS_LSS_BACKEND (self), FALSE);
  g_return_val_if_fail (g_task_is_valid (result, self), FALSE);
  g_return_val_if_fail (g_async_result_is_tagged (result,
                                                  gsd_lss_backend_publish_async),
                        FALSE);
  g_return_val_if_fail (error == NULL || *error == NULL, FALSE);

  return g_task_propagate_boolean (G_TASK (result), error);
}

static void
gsd_lss_backend_finalize (GObject *object)
{
  GsdLssBackendPrivate *priv =
    gsd_lss_backend_get_instance_private (GSD_LSS_BACKEND (object));

  g_hash_table_unref (priv->source_publications);

  G_OBJECT_CLASS (gsd_lss_backend_parent_class)->finalize (object);
}

static void
gsd_lss_backend_class_init (GsdLssBackendClass *klass)
{
  GObjectClass *object_class = G_OBJECT_CLASS (klass);

  object_class->finalize = gsd_lss_backend_finalize;
}

static void
gsd_lss_backend_init (GsdLssBackend *self)
{
  GsdLssBackendPrivate *priv = gsd_lss_backend_get_instance_private (self);

  priv->source_publications = g_hash_table_new_full (g_str_hash, g_str_equal,
                                                     g_free, g_free);
}
