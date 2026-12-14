/* -*- Mode: C; tab-width: 8; indent-tabs-mode: nil; c-basic-offset: 2 -*-
 *
 * SPDX-FileCopyrightText: 2026 Red Hat, Inc.
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "config.h"

#include <unistd.h>

#include "gsd-lss-manager.h"

#include "gsd-lss-backend.h"
#include "gsd-lss-gdm.h"
#include "gsd-lss-parser.h"
#include "gsd-lss-publisher.h"
#include "gsd-lss-source-file.h"
#include "gsd-lss-source-gsettings.h"

struct _GsdLssManager
{
  GsdApplication parent_instance;

  GCancellable *cancellable;
  GsdLssGdm *gdm;
  GPtrArray *publishers;
};

G_DEFINE_TYPE (GsdLssManager, gsd_lss_manager, GSD_TYPE_APPLICATION)

static void
add_publisher (GsdLssManager *self,
               GsdLssSource  *source,
               GsdLssBackend *backend)
{
  GsdLssPublisher *publisher;

  publisher = gsd_lss_publisher_new (source, backend);
  g_signal_connect_object (publisher, "published",
                           G_CALLBACK (gsd_lss_gdm_request_sync), self->gdm,
                           G_CONNECT_SWAPPED);
  g_ptr_array_add (self->publishers, publisher);
}

static void
on_backend_ready (GObject      *object,
                  GAsyncResult *result,
                  gpointer      user_data)
{
  g_autoptr(GsdLssManager) self = user_data;
  g_autoptr(GsdLssBackend) backend = NULL;
  g_autoptr(GsdLssParser) parser = NULL;
  g_autoptr(GHashTable) user_settings = NULL;
  g_autoptr(GHashTable) merge_settings = NULL;
  g_autoptr(GsdLssSourceUser) user = NULL;
  g_autoptr(GsdLssSourceMerge) merge = NULL;
  g_autoptr(GsdLssSourceMonitors) monitors = NULL;
  g_autofree char *monitors_path = NULL;
  g_autoptr(GError) error = NULL;

  backend = gsd_lss_backend_new_for_uid_finish (result, &error);

  /* Shutdown may have happened before backend initialization completed. */
  if (self->cancellable == NULL ||
      g_cancellable_is_cancelled (self->cancellable))
    return;

  if (backend == NULL)
    {
      g_warning ("Failed to initialize login screen settings backend: %s", error->message);
      g_application_quit (G_APPLICATION (self));
      return;
    }

  parser = gsd_lss_parser_new ();
  user_settings = gsd_lss_parser_get_exposed_settings (parser, "user");
  merge_settings = gsd_lss_parser_get_exposed_settings (parser, "merge");
  monitors_path = g_build_filename (g_get_user_config_dir (), "monitors.xml", NULL);

  user = gsd_lss_source_user_new (user_settings);
  merge = gsd_lss_source_merge_new (merge_settings);
  monitors = gsd_lss_source_monitors_new (monitors_path);

  self->gdm = gsd_lss_gdm_new ();
  self->publishers = g_ptr_array_new_with_free_func (g_object_unref);

  add_publisher (self, GSD_LSS_SOURCE (user), backend);
  add_publisher (self, GSD_LSS_SOURCE (merge), backend);
  add_publisher (self, GSD_LSS_SOURCE (monitors), backend);
}

static void
gsd_lss_manager_startup (GApplication *app)
{
  GsdLssManager *self = GSD_LSS_MANAGER (app);

  G_APPLICATION_CLASS (gsd_lss_manager_parent_class)->startup (app);

  self->cancellable = g_cancellable_new ();
  gsd_lss_backend_new_for_uid_async (getuid (),
                                     self->cancellable,
                                     on_backend_ready,
                                     g_object_ref (self));
}

static void
stop (GsdLssManager *self)
{
  if (self->cancellable != NULL)
    g_cancellable_cancel (self->cancellable);
  g_clear_object (&self->cancellable);

  /* Pending publishes retain their publisher until completion. Do not
   * request further syncs if they finish after shutdown.
   */
  if (self->publishers != NULL)
    {
      for (guint i = 0; i < self->publishers->len; i++)
        {
          GsdLssPublisher *publisher = g_ptr_array_index (self->publishers, i);

          g_signal_handlers_disconnect_by_data (publisher, self->gdm);
        }
    }

  g_clear_pointer (&self->publishers, g_ptr_array_unref);
  g_clear_object (&self->gdm);
}

static void
gsd_lss_manager_shutdown (GApplication *app)
{
  stop (GSD_LSS_MANAGER (app));

  G_APPLICATION_CLASS (gsd_lss_manager_parent_class)->shutdown (app);
}

static void
gsd_lss_manager_dispose (GObject *object)
{
  stop (GSD_LSS_MANAGER (object));

  G_OBJECT_CLASS (gsd_lss_manager_parent_class)->dispose (object);
}

static void
gsd_lss_manager_class_init (GsdLssManagerClass *klass)
{
  GObjectClass *object_class = G_OBJECT_CLASS (klass);
  GApplicationClass *application_class = G_APPLICATION_CLASS (klass);

  object_class->dispose = gsd_lss_manager_dispose;
  application_class->startup = gsd_lss_manager_startup;
  application_class->shutdown = gsd_lss_manager_shutdown;
}

static void
gsd_lss_manager_init (GsdLssManager *self)
{
}
