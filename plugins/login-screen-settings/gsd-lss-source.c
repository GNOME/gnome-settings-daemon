/* -*- Mode: C; tab-width: 8; indent-tabs-mode: nil; c-basic-offset: 2 -*-
 *
 * SPDX-FileCopyrightText: 2026 Red Hat, Inc.
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "config.h"

#include "gsd-lss-source.h"

/**
 * GsdLssSource:
 *
 * Abstract source of login screen settings. Subclasses collect full payload
 * snapshots and emit #GsdLssSource::changed when their content changes.
 * Storage and encoding are left to backends.
 */
G_DEFINE_ABSTRACT_TYPE (GsdLssSource, gsd_lss_source, G_TYPE_OBJECT)

enum
{
  CHANGED,
  N_SIGNALS
};

static guint signals[N_SIGNALS];

static void
gsd_lss_source_class_init (GsdLssSourceClass *klass)
{
  /**
   * GsdLssSource::changed:
   * @self: the source
   *
   * Emitted when the source's content changes. Call
   * gsd_lss_source_collect() to obtain a new full snapshot.
   */
  signals[CHANGED] =
    g_signal_new ("changed",
                  G_TYPE_FROM_CLASS (klass),
                  G_SIGNAL_RUN_LAST,
                  0, NULL, NULL, NULL,
                  G_TYPE_NONE, 0);
}

static void
gsd_lss_source_init (GsdLssSource *self)
{
}

/**
 * gsd_lss_source_collect:
 * @self: the source
 *
 * Collects a full snapshot. Subclasses must implement collect() and return
 * an empty container when there is nothing to contribute, rather than %NULL.
 * Subclasses return an owned reference, which is passed directly to the
 * caller.
 *
 * Returns: (transfer full): a payload snapshot
 */
GVariant *
gsd_lss_source_collect (GsdLssSource *self)
{
  GsdLssSourceClass *klass;
  GVariant *payload;

  g_return_val_if_fail (GSD_IS_LSS_SOURCE (self), NULL);

  klass = GSD_LSS_SOURCE_GET_CLASS (self);
  g_return_val_if_fail (klass->collect != NULL, NULL);

  payload = klass->collect (self);
  g_return_val_if_fail (payload != NULL, NULL);

  return g_variant_ref_sink (payload);
}

/**
 * gsd_lss_source_emit_changed:
 * @self: the source
 *
 * Emits #GsdLssSource::changed. Intended for subclasses to report changes
 * without exposing their monitoring implementation.
 */
void
gsd_lss_source_emit_changed (GsdLssSource *self)
{
  g_return_if_fail (GSD_IS_LSS_SOURCE (self));

  g_signal_emit (self, signals[CHANGED], 0);
}
