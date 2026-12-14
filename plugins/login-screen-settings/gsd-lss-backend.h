/* -*- Mode: C; tab-width: 8; indent-tabs-mode: nil; c-basic-offset: 2 -*-
 *
 * SPDX-FileCopyrightText: 2026 Red Hat, Inc.
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#pragma once

#include <gio/gio.h>

#include "gsd-lss-source.h"

G_BEGIN_DECLS

#define GSD_TYPE_LSS_BACKEND (gsd_lss_backend_get_type ())
G_DECLARE_DERIVABLE_TYPE (GsdLssBackend, gsd_lss_backend, GSD, LSS_BACKEND, GObject)

struct _GsdLssBackendClass
{
  GObjectClass parent_class;

  gboolean (*supports_source) (GsdLssBackend *self,
                               GsdLssSource  *source);
  void (*publish_async) (GsdLssBackend       *self,
                         GsdLssSource        *source,
                         GCancellable        *cancellable,
                         GAsyncReadyCallback  callback,
                         gpointer             user_data);
  gboolean (*publish_finish) (GsdLssBackend   *self,
                             GAsyncResult    *result,
                             GError         **error);
};

void gsd_lss_backend_new_for_uid_async (uid_t                uid,
                                        GCancellable        *cancellable,
                                        GAsyncReadyCallback  callback,
                                        gpointer             user_data);

GsdLssBackend *gsd_lss_backend_new_for_uid_finish (GAsyncResult  *result,
                                                   GError       **error);

void gsd_lss_backend_publish_async (GsdLssBackend       *self,
                                    GsdLssSource        *source,
                                    GCancellable        *cancellable,
                                    GAsyncReadyCallback  callback,
                                    gpointer             user_data);

gboolean gsd_lss_backend_publish_finish (GsdLssBackend  *self,
                                         GAsyncResult   *result,
                                         GError        **error);

G_END_DECLS
