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

G_END_DECLS
