/* -*- Mode: C; tab-width: 8; indent-tabs-mode: nil; c-basic-offset: 2 -*-
 *
 * SPDX-FileCopyrightText: 2026 Red Hat, Inc.
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "config.h"

#include "gsd-lss-publisher.h"

/**
 * GsdLssPublisher:
 *
 * Publishes a source at construction and whenever its content changes.
 * The backend handles latest-wins cancellation; successful publishes emit
 * #GsdLssPublisher::published so callers can request a GDM sync.
 */
struct _GsdLssPublisher
{
  GObject parent_instance;

  GsdLssSource *source;
  GsdLssBackend *backend;
};

G_DEFINE_TYPE (GsdLssPublisher, gsd_lss_publisher, G_TYPE_OBJECT)

enum
{
  PUBLISHED,
  N_SIGNALS
};

static guint signals[N_SIGNALS];

static void
on_publish_done (GObject      *object,
                 GAsyncResult *result,
                 gpointer      user_data)
{
  g_autoptr(GsdLssPublisher) self = user_data;
  g_autoptr(GError) error = NULL;

  if (!gsd_lss_backend_publish_finish (GSD_LSS_BACKEND (object), result, &error))
    {
      if (!g_error_matches (error, G_IO_ERROR, G_IO_ERROR_CANCELLED))
        g_warning ("Failed to publish login screen settings: %s", error->message);
      return;
    }

  g_signal_emit (self, signals[PUBLISHED], 0);
}

static void
publish (GsdLssPublisher *self)
{
  gsd_lss_backend_publish_async (self->backend,
                                 self->source,
                                 NULL,
                                 on_publish_done,
                                 g_object_ref (self));
}

static void
gsd_lss_publisher_dispose (GObject *object)
{
  GsdLssPublisher *self = GSD_LSS_PUBLISHER (object);

  if (self->source != NULL)
    g_signal_handlers_disconnect_by_data (self->source, self);

  g_clear_object (&self->source);
  g_clear_object (&self->backend);

  G_OBJECT_CLASS (gsd_lss_publisher_parent_class)->dispose (object);
}

static void
gsd_lss_publisher_class_init (GsdLssPublisherClass *klass)
{
  GObjectClass *object_class = G_OBJECT_CLASS (klass);

  object_class->dispose = gsd_lss_publisher_dispose;

  /**
   * GsdLssPublisher::published:
   * @self: the publisher
   *
   * Emitted after a successful publish, including the initial snapshot.
   * Failed or cancelled requests do not emit this signal.
   */
  signals[PUBLISHED] =
    g_signal_new ("published",
                  G_TYPE_FROM_CLASS (klass),
                  G_SIGNAL_RUN_LAST,
                  0, NULL, NULL, NULL,
                  G_TYPE_NONE, 0);
}

static void
gsd_lss_publisher_init (GsdLssPublisher *self)
{
}

/**
 * gsd_lss_publisher_new:
 * @source: source to watch and publish
 * @backend: backend to publish to
 *
 * Retains @source and @backend and immediately starts publishing a snapshot.
 * Further changes are published without a timer or a separate pending queue.
 * Each request retains the publisher until its asynchronous callback completes.
 *
 * Returns: (transfer full): a new publisher
 */
GsdLssPublisher *
gsd_lss_publisher_new (GsdLssSource  *source,
                       GsdLssBackend *backend)
{
  GsdLssPublisher *self;

  g_return_val_if_fail (GSD_IS_LSS_SOURCE (source), NULL);
  g_return_val_if_fail (GSD_IS_LSS_BACKEND (backend), NULL);

  self = g_object_new (GSD_TYPE_LSS_PUBLISHER, NULL);
  self->source = g_object_ref (source);
  self->backend = g_object_ref (backend);

  g_signal_connect_object (source, "changed",
                           G_CALLBACK (publish), self,
                           G_CONNECT_SWAPPED);
  publish (self);

  return self;
}
