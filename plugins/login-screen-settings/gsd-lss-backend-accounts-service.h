/* -*- Mode: C; tab-width: 8; indent-tabs-mode: nil; c-basic-offset: 2 -*-
 *
 * SPDX-FileCopyrightText: 2026 Red Hat, Inc.
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#pragma once

#include <sys/types.h>

#include "gsd-lss-backend.h"

G_BEGIN_DECLS

#define GSD_TYPE_LSS_BACKEND_ACCOUNTS_SERVICE (gsd_lss_backend_accounts_service_get_type ())
G_DECLARE_FINAL_TYPE (GsdLssBackendAccountsService, gsd_lss_backend_accounts_service,
                      GSD, LSS_BACKEND_ACCOUNTS_SERVICE, GsdLssBackend)

void gsd_lss_backend_accounts_service_new_for_uid_async (uid_t                uid,
                                                         GCancellable        *cancellable,
                                                         GAsyncReadyCallback  callback,
                                                         gpointer             user_data);

GsdLssBackendAccountsService *gsd_lss_backend_accounts_service_new_for_uid_finish (GAsyncResult  *result,
                                                                                   GError       **error);

G_END_DECLS
