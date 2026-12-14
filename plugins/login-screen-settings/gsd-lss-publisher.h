/* -*- Mode: C; tab-width: 8; indent-tabs-mode: nil; c-basic-offset: 2 -*-
 *
 * SPDX-FileCopyrightText: 2026 Red Hat, Inc.
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#pragma once

#include "gsd-lss-backend.h"
#include "gsd-lss-source.h"

G_BEGIN_DECLS

#define GSD_TYPE_LSS_PUBLISHER (gsd_lss_publisher_get_type ())
G_DECLARE_FINAL_TYPE (GsdLssPublisher, gsd_lss_publisher, GSD, LSS_PUBLISHER, GObject)

GsdLssPublisher *gsd_lss_publisher_new (GsdLssSource  *source,
                                        GsdLssBackend *backend);

G_END_DECLS
