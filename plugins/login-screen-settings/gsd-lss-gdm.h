/* -*- Mode: C; tab-width: 8; indent-tabs-mode: nil; c-basic-offset: 2 -*-
 *
 * SPDX-FileCopyrightText: 2026 Red Hat, Inc.
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#pragma once

#include <gio/gio.h>

G_BEGIN_DECLS

#define GSD_TYPE_LSS_GDM (gsd_lss_gdm_get_type ())
G_DECLARE_FINAL_TYPE (GsdLssGdm, gsd_lss_gdm, GSD, LSS_GDM, GObject)

GsdLssGdm *gsd_lss_gdm_new (void);

void gsd_lss_gdm_request_sync (GsdLssGdm *self);

G_END_DECLS
