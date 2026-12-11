/* -*- Mode: C; tab-width: 8; indent-tabs-mode: nil; c-basic-offset: 2 -*-
 *
 * SPDX-FileCopyrightText: 2026 Red Hat, Inc.
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#pragma once

#include <glib-object.h>

G_BEGIN_DECLS

#define GSD_TYPE_LSS_PARSER (gsd_lss_parser_get_type ())
G_DECLARE_FINAL_TYPE (GsdLssParser, gsd_lss_parser, GSD, LSS_PARSER, GObject)

GsdLssParser *gsd_lss_parser_new (void);

GHashTable *gsd_lss_parser_get_exposed_settings (GsdLssParser *self,
                                                 const char   *strategy);

G_END_DECLS
