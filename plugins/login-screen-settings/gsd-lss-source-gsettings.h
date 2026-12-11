/* -*- Mode: C; tab-width: 8; indent-tabs-mode: nil; c-basic-offset: 2 -*-
 *
 * SPDX-FileCopyrightText: 2026 Red Hat, Inc.
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#pragma once

#include "gsd-lss-source.h"

G_BEGIN_DECLS

#define GSD_TYPE_LSS_SOURCE_GSETTINGS (gsd_lss_source_gsettings_get_type ())
G_DECLARE_DERIVABLE_TYPE (GsdLssSourceGSettings, gsd_lss_source_gsettings,
                          GSD, LSS_SOURCE_GSETTINGS, GsdLssSource)

struct _GsdLssSourceGSettingsClass
{
  GsdLssSourceClass parent_class;
};

#define GSD_TYPE_LSS_SOURCE_USER (gsd_lss_source_user_get_type ())
G_DECLARE_FINAL_TYPE (GsdLssSourceUser, gsd_lss_source_user,
                      GSD, LSS_SOURCE_USER, GsdLssSourceGSettings)

GsdLssSourceUser *gsd_lss_source_user_new (GHashTable *exposed_settings);

#define GSD_TYPE_LSS_SOURCE_MERGE (gsd_lss_source_merge_get_type ())
G_DECLARE_FINAL_TYPE (GsdLssSourceMerge, gsd_lss_source_merge,
                      GSD, LSS_SOURCE_MERGE, GsdLssSourceGSettings)

GsdLssSourceMerge *gsd_lss_source_merge_new (GHashTable *exposed_settings);

G_END_DECLS
