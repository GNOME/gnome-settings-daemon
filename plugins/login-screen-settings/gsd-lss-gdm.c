/* -*- Mode: C; tab-width: 8; indent-tabs-mode: nil; c-basic-offset: 2 -*-
 *
 * SPDX-FileCopyrightText: 2026 Red Hat, Inc.
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "config.h"

#include "gsd-lss-gdm.h"

#include "gdm-login-screen-settings.h"

#define GDM_BUS_NAME "org.gnome.DisplayManager.LoginScreenSettings"
#define GDM_PATH     "/org/gnome/DisplayManager/LoginScreenSettings"

struct _GsdLssGdm
{
  GObject parent_instance;

  GdmLoginScreenSettings *proxy;
  gboolean creating_proxy;
};

G_DEFINE_TYPE (GsdLssGdm, gsd_lss_gdm, G_TYPE_OBJECT)

static void
on_sync_done (GObject      *object,
              GAsyncResult *result,
              gpointer      user_data)
{
  g_autoptr(GError) error = NULL;

  if (!gdm_login_screen_settings_call_sync_finish (GDM_LOGIN_SCREEN_SETTINGS (object),
                                                   result,
                                                   &error))
    {
      g_warning ("Failed to synchronize login screen settings: %s", error->message);
    }
}

static void
on_proxy_ready (GObject      *object,
                GAsyncResult *result,
                gpointer      user_data)
{
  g_autoptr(GsdLssGdm) self = user_data;
  g_autoptr(GError) error = NULL;

  self->creating_proxy = FALSE;
  self->proxy = gdm_login_screen_settings_proxy_new_for_bus_finish (result, &error);
  if (self->proxy == NULL)
    {
      g_warning ("Failed to create GDM login screen settings proxy: %s", error->message);
      return;
    }

  gsd_lss_gdm_request_sync (self);
}

/**
 * gsd_lss_gdm_request_sync:
 * @self: the GDM wrapper
 *
 * Asks GDM to re-read published settings.
 * The request is asynchronous and failures are logged. Requests made while
 * the proxy is being created are served by a single Sync() call once ready.
 */
void
gsd_lss_gdm_request_sync (GsdLssGdm *self)
{
  g_return_if_fail (GSD_IS_LSS_GDM (self));

  if (self->proxy != NULL)
    {
      gdm_login_screen_settings_call_sync (self->proxy, NULL, on_sync_done, NULL);
      return;
    }

  if (self->creating_proxy)
    return;

  self->creating_proxy = TRUE;
  gdm_login_screen_settings_proxy_new_for_bus (G_BUS_TYPE_SYSTEM,
                                               G_DBUS_PROXY_FLAGS_DO_NOT_LOAD_PROPERTIES |
                                               G_DBUS_PROXY_FLAGS_DO_NOT_CONNECT_SIGNALS |
                                               G_DBUS_PROXY_FLAGS_DO_NOT_AUTO_START_AT_CONSTRUCTION,
                                               GDM_BUS_NAME,
                                               GDM_PATH,
                                               NULL,
                                               on_proxy_ready,
                                               g_object_ref (self));
}

static void
gsd_lss_gdm_dispose (GObject *object)
{
  GsdLssGdm *self = GSD_LSS_GDM (object);

  g_clear_object (&self->proxy);

  G_OBJECT_CLASS (gsd_lss_gdm_parent_class)->dispose (object);
}

static void
gsd_lss_gdm_class_init (GsdLssGdmClass *klass)
{
  GObjectClass *object_class = G_OBJECT_CLASS (klass);

  object_class->dispose = gsd_lss_gdm_dispose;
}

static void
gsd_lss_gdm_init (GsdLssGdm *self)
{
}

GsdLssGdm *
gsd_lss_gdm_new (void)
{
  return g_object_new (GSD_TYPE_LSS_GDM, NULL);
}
