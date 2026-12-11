/* -*- Mode: C; tab-width: 8; indent-tabs-mode: nil; c-basic-offset: 2 -*-
 *
 * SPDX-FileCopyrightText: 2026 Red Hat, Inc.
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#pragma once

#include "gsd-lss-source.h"

G_BEGIN_DECLS

#define GSD_TYPE_LSS_SOURCE_FILE (gsd_lss_source_file_get_type ())
G_DECLARE_DERIVABLE_TYPE (GsdLssSourceFile, gsd_lss_source_file,
                          GSD, LSS_SOURCE_FILE, GsdLssSource)

struct _GsdLssSourceFileClass
{
  GsdLssSourceClass parent_class;
};

#define GSD_TYPE_LSS_SOURCE_MONITORS (gsd_lss_source_monitors_get_type ())
G_DECLARE_FINAL_TYPE (GsdLssSourceMonitors, gsd_lss_source_monitors,
                      GSD, LSS_SOURCE_MONITORS, GsdLssSourceFile)

GsdLssSourceMonitors *gsd_lss_source_monitors_new (const char *path);

G_END_DECLS
