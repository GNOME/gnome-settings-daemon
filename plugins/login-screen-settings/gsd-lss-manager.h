/* -*- Mode: C; tab-width: 8; indent-tabs-mode: nil; c-basic-offset: 2 -*-
 *
 * SPDX-FileCopyrightText: 2026 Red Hat, Inc.
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#pragma once

#include "gsd-application.h"

G_BEGIN_DECLS

#define GSD_TYPE_LSS_MANAGER (gsd_lss_manager_get_type ())
G_DECLARE_FINAL_TYPE (GsdLssManager, gsd_lss_manager, GSD, LSS_MANAGER, GsdApplication)

G_END_DECLS
