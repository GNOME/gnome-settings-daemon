/* -*- Mode: C; tab-width: 8; indent-tabs-mode: nil; c-basic-offset: 2 -*-
 *
 * SPDX-FileCopyrightText: 2026 Red Hat, Inc.
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#pragma once

#include <glib-object.h>

G_BEGIN_DECLS

#define GSD_TYPE_LSS_SOURCE (gsd_lss_source_get_type ())
G_DECLARE_DERIVABLE_TYPE (GsdLssSource, gsd_lss_source, GSD, LSS_SOURCE, GObject)

struct _GsdLssSourceClass
{
  GObjectClass parent_class;

  GVariant *(*collect) (GsdLssSource *self);
};

GVariant *gsd_lss_source_collect (GsdLssSource *self);

void gsd_lss_source_emit_changed (GsdLssSource *self);

G_END_DECLS
