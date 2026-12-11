/* -*- Mode: C; tab-width: 8; indent-tabs-mode: nil; c-basic-offset: 2 -*-
 *
 * SPDX-FileCopyrightText: 2026 Red Hat, Inc.
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "config.h"

#include "gsd-lss-backend-accounts-service.h"
#include "gsd-lss-source-file.h"
#include "gsd-lss-source-gsettings.h"

#define ACCOUNTS_BUS_NAME           "org.freedesktop.Accounts"
#define ACCOUNTS_PATH               "/org/freedesktop/Accounts"
#define ACCOUNTS_IFACE              "org.freedesktop.Accounts"
#define DBUS_PROPERTIES_IFACE       "org.freedesktop.DBus.Properties"
#define LOGIN_SCREEN_SETTINGS_IFACE "org.gnome.SettingsDaemon.LoginScreenSettings"

struct _GsdLssBackendAccountsService
{
  GsdLssBackend parent_instance;

  GDBusProxy *proxy;
};

G_DEFINE_TYPE (GsdLssBackendAccountsService, gsd_lss_backend_accounts_service, GSD_TYPE_LSS_BACKEND)

static const struct
{
  GType (*type) (void);
  const char *property;
} names[] = {
  { gsd_lss_source_user_get_type,     "UserSettings"  },
  { gsd_lss_source_merge_get_type,    "MergeSettings" },
  { gsd_lss_source_monitors_get_type, "Monitors"      },
};

static const char *
get_property_name (GsdLssSource *source)
{
  for (guint i = 0; i < G_N_ELEMENTS (names); i++)
    {
      if (g_type_is_a (G_OBJECT_TYPE (source), names[i].type ()))
        return names[i].property;
    }

  return NULL;
}

static gboolean
gsd_lss_backend_accounts_service_supports_source (GsdLssBackend *backend,
                                                 GsdLssSource  *source)
{
  return get_property_name (source) != NULL;
}

static void
on_properties_set_done (GObject      *object,
                        GAsyncResult *result,
                        gpointer      user_data)
{
  g_autoptr(GTask) task = user_data;
  g_autoptr(GVariant) reply = NULL;
  g_autoptr(GError) error = NULL;

  reply = g_dbus_proxy_call_finish (G_DBUS_PROXY (object), result, &error);
  if (reply == NULL)
    g_task_return_error (task, g_steal_pointer (&error));
  else
    g_task_return_boolean (task, TRUE);
}

static void
gsd_lss_backend_accounts_service_publish_async (GsdLssBackend       *backend,
                                                GsdLssSource        *source,
                                                GCancellable        *cancellable,
                                                GAsyncReadyCallback  callback,
                                                gpointer             user_data)
{
  GsdLssBackendAccountsService *self = GSD_LSS_BACKEND_ACCOUNTS_SERVICE (backend);
  g_autoptr(GTask) task = NULL;
  g_autoptr(GVariant) payload = NULL;
  const char *property = get_property_name (source);

  task = g_task_new (self, cancellable, callback, user_data);
  g_task_set_source_tag (task, gsd_lss_backend_accounts_service_publish_async);

  if (g_task_return_error_if_cancelled (task))
    return;

  g_assert (property != NULL);
  payload = gsd_lss_source_collect (source);

  if (g_task_return_error_if_cancelled (task))
    return;

  /* Cancellation or timeout only ends the local wait, not the remote write.
   * Wait for the reply before allowing the next publication to proceed. */
  g_dbus_proxy_call (self->proxy,
                     "Set",
                     g_variant_new ("(ssv)",
                                    LOGIN_SCREEN_SETTINGS_IFACE,
                                    property,
                                    payload),
                     G_DBUS_CALL_FLAGS_NONE,
                     -1,
                     NULL,
                     on_properties_set_done,
                     g_steal_pointer (&task));
}

static gboolean
gsd_lss_backend_accounts_service_publish_finish (GsdLssBackend  *backend,
                                                 GAsyncResult   *result,
                                                 GError        **error)
{
  g_return_val_if_fail (g_task_is_valid (result, backend), FALSE);
  g_return_val_if_fail (g_async_result_is_tagged (result,
                        gsd_lss_backend_accounts_service_publish_async), FALSE);

  return g_task_propagate_boolean (G_TASK (result), error);
}

static void
on_proxy_ready (GObject      *object,
                GAsyncResult *result,
                gpointer      user_data)
{
  g_autoptr(GTask) task = user_data;
  g_autoptr(GDBusProxy) proxy = NULL;
  g_autoptr(GError) error = NULL;
  GsdLssBackendAccountsService *self;

  proxy = g_dbus_proxy_new_finish (result, &error);
  if (proxy == NULL)
    {
      g_task_return_error (task, g_steal_pointer (&error));
      return;
    }

  self = g_object_new (GSD_TYPE_LSS_BACKEND_ACCOUNTS_SERVICE, NULL);
  self->proxy = g_steal_pointer (&proxy);
  g_task_return_pointer (task, self, g_object_unref);
}

static void
on_user_found (GObject      *object,
               GAsyncResult *result,
               gpointer      user_data)
{
  g_autoptr(GTask) task = user_data;
  g_autoptr(GVariant) reply = NULL;
  g_autoptr(GError) error = NULL;
  GCancellable *cancellable = g_task_get_cancellable (task);
  const char *path;

  reply = g_dbus_connection_call_finish (G_DBUS_CONNECTION (object), result, &error);
  if (reply == NULL)
    {
      g_task_return_error (task, g_steal_pointer (&error));
      return;
    }

  g_variant_get (reply, "(&o)", &path);
  g_dbus_proxy_new (G_DBUS_CONNECTION (object),
                    G_DBUS_PROXY_FLAGS_DO_NOT_LOAD_PROPERTIES |
                    G_DBUS_PROXY_FLAGS_DO_NOT_CONNECT_SIGNALS,
                    NULL,
                    ACCOUNTS_BUS_NAME,
                    path,
                    DBUS_PROPERTIES_IFACE,
                    cancellable,
                    on_proxy_ready,
                    g_steal_pointer (&task));
}

static void
on_bus_ready (GObject      *object,
              GAsyncResult *result,
              gpointer      user_data)
{
  g_autoptr(GTask) task = user_data;
  g_autoptr(GDBusConnection) connection = NULL;
  g_autoptr(GError) error = NULL;
  GCancellable *cancellable = g_task_get_cancellable (task);
  uid_t uid = GPOINTER_TO_UINT (g_task_get_task_data (task));

  connection = g_bus_get_finish (result, &error);
  if (connection == NULL)
    {
      g_task_return_error (task, g_steal_pointer (&error));
      return;
    }

  g_dbus_connection_call (connection,
                          ACCOUNTS_BUS_NAME,
                          ACCOUNTS_PATH,
                          ACCOUNTS_IFACE,
                          "FindUserById",
                          g_variant_new ("(x)", (gint64) uid),
                          G_VARIANT_TYPE ("(o)"),
                          G_DBUS_CALL_FLAGS_NONE,
                          -1,
                          cancellable,
                          on_user_found,
                          g_steal_pointer (&task));
}

/**
 * gsd_lss_backend_accounts_service_new_for_uid_async:
 * @uid: user whose login screen settings are to be stored
 * @cancellable: (nullable): optional cancellation of construction
 * @callback: (nullable): callback invoked when construction completes
 * @user_data: data for @callback
 *
 * Creates a backend using the user's AccountsService object on the system bus.
 */
void
gsd_lss_backend_accounts_service_new_for_uid_async (uid_t                uid,
                                                    GCancellable        *cancellable,
                                                    GAsyncReadyCallback  callback,
                                                    gpointer             user_data)
{
  g_autoptr(GTask) task = NULL;

  g_return_if_fail (cancellable == NULL || G_IS_CANCELLABLE (cancellable));

  task = g_task_new (NULL, cancellable, callback, user_data);
  g_task_set_source_tag (task, gsd_lss_backend_accounts_service_new_for_uid_async);
  g_task_set_task_data (task, GUINT_TO_POINTER (uid), NULL);

  if (g_task_return_error_if_cancelled (task))
    return;

  g_bus_get (G_BUS_TYPE_SYSTEM,
             cancellable,
             on_bus_ready,
             g_steal_pointer (&task));
}

/**
 * gsd_lss_backend_accounts_service_new_for_uid_finish:
 * @result: result of gsd_lss_backend_accounts_service_new_for_uid_async()
 * @error: return location for an error
 *
 * Returns: (transfer full): the backend, or %NULL on error or cancellation
 */
GsdLssBackendAccountsService *
gsd_lss_backend_accounts_service_new_for_uid_finish (GAsyncResult  *result,
                                                    GError       **error)
{
  g_return_val_if_fail (g_task_is_valid (result, NULL), NULL);
  g_return_val_if_fail (g_async_result_is_tagged (result,
                        gsd_lss_backend_accounts_service_new_for_uid_async), NULL);
  g_return_val_if_fail (error == NULL || *error == NULL, NULL);

  return g_task_propagate_pointer (G_TASK (result), error);
}

static void
gsd_lss_backend_accounts_service_dispose (GObject *object)
{
  GsdLssBackendAccountsService *self = GSD_LSS_BACKEND_ACCOUNTS_SERVICE (object);

  g_clear_object (&self->proxy);

  G_OBJECT_CLASS (gsd_lss_backend_accounts_service_parent_class)->dispose (object);
}

static void
gsd_lss_backend_accounts_service_class_init (GsdLssBackendAccountsServiceClass *klass)
{
  GObjectClass *object_class = G_OBJECT_CLASS (klass);
  GsdLssBackendClass *backend_class = GSD_LSS_BACKEND_CLASS (klass);

  object_class->dispose = gsd_lss_backend_accounts_service_dispose;
  backend_class->supports_source = gsd_lss_backend_accounts_service_supports_source;
  backend_class->publish_async = gsd_lss_backend_accounts_service_publish_async;
  backend_class->publish_finish = gsd_lss_backend_accounts_service_publish_finish;
}

static void
gsd_lss_backend_accounts_service_init (GsdLssBackendAccountsService *self)
{
}
