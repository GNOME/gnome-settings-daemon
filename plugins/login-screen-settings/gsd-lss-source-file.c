/* -*- Mode: C; tab-width: 8; indent-tabs-mode: nil; c-basic-offset: 2 -*-
 *
 * SPDX-FileCopyrightText: 2026 Red Hat, Inc.
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "config.h"

#include <errno.h>
#include <gio/gio.h>
#include <gio/gunixinputstream.h>
#include <fcntl.h>
#include <sys/stat.h>


#include "gsd-lss-source-file.h"

#define MAX_FILE_SIZE (1024 * 1024)

/**
 * GsdLssSourceFile:
 *
 * Shared collection and watching for file sources. Construct with the file's
 * "path"; atomic replacements are monitored as well as in-place changes.
 *
 * Collects raw bytes as ay, limited to 1 MiB. Missing, unreadable, nonregular or
 * oversized files contribute an empty payload. Subclasses identify which file
 * is published.
 */
typedef struct
{
  GFile *file;
  GFileMonitor *monitor;
} GsdLssSourceFilePrivate;

G_DEFINE_ABSTRACT_TYPE_WITH_PRIVATE (GsdLssSourceFile,
                                     gsd_lss_source_file,
                                     GSD_TYPE_LSS_SOURCE)

enum
{
  PROP_0,
  PROP_PATH,
  N_PROPS
};

static GParamSpec *properties[N_PROPS];

static GVariant *
gsd_lss_source_file_collect (GsdLssSource *source)
{
  GsdLssSourceFilePrivate *priv =
    gsd_lss_source_file_get_instance_private (GSD_LSS_SOURCE_FILE (source));
  g_autoptr(GInputStream) stream = NULL;
  g_autoptr(GError) error = NULL;
  g_autofree char *path = NULL;
  g_autofree char *contents = NULL;
  g_autoptr(GBytes) bytes = NULL;
  struct stat statbuf;
  int fd;
  gsize length;

  path = g_file_get_path (priv->file);
  fd = open (path, O_RDONLY | O_NONBLOCK | O_CLOEXEC);
  if (fd == -1)
    {
      if (errno != ENOENT)
        g_warning ("Cannot open '%s': %s", path, g_strerror (errno));
      goto empty;
    }

  stream = g_unix_input_stream_new (fd, TRUE);
  if (fstat (fd, &statbuf) == -1)
    {
      g_warning ("Cannot inspect '%s': %s", path, g_strerror (errno));
      goto empty;
    }

  if (!S_ISREG (statbuf.st_mode))
    {
      g_warning ("Cannot collect '%s': not a regular file", path);
      goto empty;
    }

  /* Read one extra byte to detect oversized files without loading them all.
   * Checking the size before reading would race with concurrent writes.
   */
  contents = g_malloc (MAX_FILE_SIZE + 1);
  if (!g_input_stream_read_all (stream,
                                contents, MAX_FILE_SIZE + 1,
                                &length, NULL, &error))
    {
      g_warning ("Cannot read '%s': %s", path, error->message);
      goto empty;
    }

  if (length > MAX_FILE_SIZE)
    {
      g_warning ("Cannot collect '%s': file exceeds the 1 MiB limit", path);
      goto empty;
    }

  bytes = g_bytes_new_take (g_steal_pointer (&contents), length);
  return g_variant_new_from_bytes (G_VARIANT_TYPE ("ay"), bytes, TRUE);

empty:
  return g_variant_new_fixed_array (G_VARIANT_TYPE_BYTE, NULL, 0, 1);
}

static void
on_file_changed (GFileMonitor     *monitor,
                 GFile            *file,
                 GFile            *other_file,
                 GFileMonitorEvent event_type,
                 GsdLssSourceFile *self)
{
  switch (event_type)
    {
    case G_FILE_MONITOR_EVENT_CHANGED:
    case G_FILE_MONITOR_EVENT_CHANGES_DONE_HINT:
    case G_FILE_MONITOR_EVENT_CREATED:
    case G_FILE_MONITOR_EVENT_DELETED:
    case G_FILE_MONITOR_EVENT_MOVED:
    case G_FILE_MONITOR_EVENT_RENAMED:
    case G_FILE_MONITOR_EVENT_MOVED_IN:
    case G_FILE_MONITOR_EVENT_MOVED_OUT:
      gsd_lss_source_emit_changed (GSD_LSS_SOURCE (self));
      break;
    default:
      break;
    }
}

static void
gsd_lss_source_file_constructed (GObject *object)
{
  GsdLssSourceFile *self = GSD_LSS_SOURCE_FILE (object);
  GsdLssSourceFilePrivate *priv =
    gsd_lss_source_file_get_instance_private (self);
  g_autoptr(GError) error = NULL;

  G_OBJECT_CLASS (gsd_lss_source_file_parent_class)->constructed (object);

  g_return_if_fail (priv->file != NULL);

  priv->monitor = g_file_monitor_file (priv->file,
                                       G_FILE_MONITOR_WATCH_MOVES,
                                       NULL, &error);
  if (priv->monitor == NULL)
    {
      g_autofree char *path = g_file_get_path (priv->file);

      g_warning ("Cannot watch '%s': %s", path, error->message);
      return;
    }

  g_signal_connect (priv->monitor, "changed",
                    G_CALLBACK (on_file_changed), self);
}

static void
gsd_lss_source_file_get_property (GObject    *object,
                                  guint       prop_id,
                                  GValue     *value,
                                  GParamSpec *pspec)
{
  GsdLssSourceFilePrivate *priv =
    gsd_lss_source_file_get_instance_private (GSD_LSS_SOURCE_FILE (object));

  switch (prop_id)
    {
    case PROP_PATH:
      g_value_take_string (value, g_file_get_path (priv->file));
      break;
    default:
      G_OBJECT_WARN_INVALID_PROPERTY_ID (object, prop_id, pspec);
    }
}

static void
gsd_lss_source_file_set_property (GObject      *object,
                                  guint         prop_id,
                                  const GValue *value,
                                  GParamSpec   *pspec)
{
  GsdLssSourceFilePrivate *priv =
    gsd_lss_source_file_get_instance_private (GSD_LSS_SOURCE_FILE (object));

  switch (prop_id)
    {
    case PROP_PATH:
      g_clear_object (&priv->file);
      if (g_value_get_string (value) != NULL)
        priv->file = g_file_new_for_path (g_value_get_string (value));
      break;
    default:
      G_OBJECT_WARN_INVALID_PROPERTY_ID (object, prop_id, pspec);
    }
}

static void
gsd_lss_source_file_dispose (GObject *object)
{
  GsdLssSourceFilePrivate *priv =
    gsd_lss_source_file_get_instance_private (GSD_LSS_SOURCE_FILE (object));

  if (priv->monitor != NULL)
    {
      g_signal_handlers_disconnect_by_data (priv->monitor, object);
      g_file_monitor_cancel (priv->monitor);
      g_clear_object (&priv->monitor);
    }
  g_clear_object (&priv->file);

  G_OBJECT_CLASS (gsd_lss_source_file_parent_class)->dispose (object);
}

static void
gsd_lss_source_file_class_init (GsdLssSourceFileClass *klass)
{
  GObjectClass *object_class = G_OBJECT_CLASS (klass);
  GsdLssSourceClass *source_class = GSD_LSS_SOURCE_CLASS (klass);

  object_class->constructed = gsd_lss_source_file_constructed;
  object_class->get_property = gsd_lss_source_file_get_property;
  object_class->set_property = gsd_lss_source_file_set_property;
  object_class->dispose = gsd_lss_source_file_dispose;

  source_class->collect = gsd_lss_source_file_collect;

  properties[PROP_PATH] =
    g_param_spec_string ("path", NULL, NULL,
                         NULL,
                         G_PARAM_READWRITE | G_PARAM_CONSTRUCT_ONLY |
                         G_PARAM_STATIC_STRINGS);

  g_object_class_install_properties (object_class, N_PROPS, properties);
}

static void
gsd_lss_source_file_init (GsdLssSourceFile *self)
{
}

/**
 * GsdLssSourceMonitors:
 *
 * The user's monitors.xml, to be applied at the login screen. Collection and
 * watching are inherited; the concrete type lets backends identify the
 * monitors payload.
 */
struct _GsdLssSourceMonitors
{
  GsdLssSourceFile parent_instance;
};

G_DEFINE_TYPE (GsdLssSourceMonitors, gsd_lss_source_monitors, GSD_TYPE_LSS_SOURCE_FILE)

static void
gsd_lss_source_monitors_class_init (GsdLssSourceMonitorsClass *klass)
{
}

static void
gsd_lss_source_monitors_init (GsdLssSourceMonitors *self)
{
}

/**
 * gsd_lss_source_monitors_new:
 * @path: path to the user's monitors.xml
 *
 * Returns: (transfer full): a new monitors source
 */
GsdLssSourceMonitors *
gsd_lss_source_monitors_new (const char *path)
{
  g_return_val_if_fail (path != NULL, NULL);

  return g_object_new (GSD_TYPE_LSS_SOURCE_MONITORS,
                       "path", path,
                       NULL);
}
