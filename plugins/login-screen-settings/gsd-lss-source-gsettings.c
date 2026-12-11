/* -*- Mode: C; tab-width: 8; indent-tabs-mode: nil; c-basic-offset: 2 -*-
 *
 * SPDX-FileCopyrightText: 2026 Red Hat, Inc.
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "config.h"

#include <gio/gio.h>

#include "gsd-lss-source-gsettings.h"

/**
 * GsdLssSourceGSettings:
 *
 * Shared collection and key watching for GSettings sources. Construct with
 * the parser's key names as "exposed-settings"; the source retains a reference
 * to that table, which must not be modified afterwards.
 *
 * collect() returns explicitly set, non-default values as a{sa{sv}}:
 * schema ID (s) → key name (s) → value (v).
 * This format is shared by user and merge sources; subclasses identify which
 * exposed key set is published.
 */
typedef struct
{
  GHashTable *exposed_settings;
  GHashTable *settings;
} GsdLssSourceGSettingsPrivate;

G_DEFINE_ABSTRACT_TYPE_WITH_PRIVATE (GsdLssSourceGSettings,
                                     gsd_lss_source_gsettings,
                                     GSD_TYPE_LSS_SOURCE)

enum
{
  PROP_0,
  PROP_EXPOSED_SETTINGS,
  N_PROPS
};

static GParamSpec *properties[N_PROPS];

static GVariant *
gsd_lss_source_gsettings_collect (GsdLssSource *source)
{
  GsdLssSourceGSettings *self = GSD_LSS_SOURCE_GSETTINGS (source);
  GsdLssSourceGSettingsPrivate *priv =
    gsd_lss_source_gsettings_get_instance_private (self);
  GVariantBuilder payload_builder;
  GHashTableIter iter;
  gpointer schema_id, settings;

  g_variant_builder_init (&payload_builder, G_VARIANT_TYPE ("a{sa{sv}}"));

  g_hash_table_iter_init (&iter, priv->settings);
  while (g_hash_table_iter_next (&iter, &schema_id, &settings))
    {
      GPtrArray *keys = g_hash_table_lookup (priv->exposed_settings, schema_id);
      GVariantBuilder schema_builder;
      g_autoptr(GVariant) schema_payload = NULL;

      g_variant_builder_init (&schema_builder, G_VARIANT_TYPE_VARDICT);

      for (size_t i = 0; i < keys->len; i++)
        {
          const char *key = g_ptr_array_index (keys, i);
          g_autoptr(GVariant) value = NULL;
          g_autoptr(GVariant) default_value = NULL;

          value = g_settings_get_user_value (settings, key);
          if (value == NULL)
            continue;

          default_value = g_settings_get_default_value (settings, key);
          if (g_variant_equal (value, default_value))
            continue;

          g_variant_builder_add (&schema_builder, "{sv}", key, value);
        }

      schema_payload = g_variant_builder_end (&schema_builder);
      if (g_variant_n_children (schema_payload) == 0)
        continue;

      g_variant_builder_add (&payload_builder, "{s@a{sv}}",
                             schema_id, g_steal_pointer (&schema_payload));
    }

  return g_variant_builder_end (&payload_builder);
}

static void
on_settings_changed (GSettings             *settings,
                     const char            *key,
                     GsdLssSourceGSettings *self)
{
  gsd_lss_source_emit_changed (GSD_LSS_SOURCE (self));
}

static void
gsd_lss_source_gsettings_constructed (GObject *object)
{
  GsdLssSourceGSettings *self = GSD_LSS_SOURCE_GSETTINGS (object);
  GsdLssSourceGSettingsPrivate *priv =
    gsd_lss_source_gsettings_get_instance_private (self);
  GHashTableIter iter;
  gpointer schema_id, exposed_keys;

  G_OBJECT_CLASS (gsd_lss_source_gsettings_parent_class)->constructed (object);

  g_return_if_fail (priv->exposed_settings != NULL);

  g_hash_table_iter_init (&iter, priv->exposed_settings);
  while (g_hash_table_iter_next (&iter, &schema_id, &exposed_keys))
    {
      GSettings *settings;
      GPtrArray *keys = exposed_keys;

      settings = g_settings_new (schema_id);
      g_hash_table_insert (priv->settings, g_strdup (schema_id), settings);

      for (size_t i = 0; i < keys->len; i++)
        {
          const char *key = g_ptr_array_index (keys, i);
          g_autofree char *signal = NULL;
          g_autoptr(GVariant) value = NULL;

          signal = g_strdup_printf ("changed::%s", key);
          g_signal_connect (settings, signal,
                            G_CALLBACK (on_settings_changed), self);

          /* GSettings only notifies keys read after connecting ::changed. */
          value = g_settings_get_value (settings, key);
        }
    }
}

static void
gsd_lss_source_gsettings_get_property (GObject    *object,
                                      guint       prop_id,
                                      GValue     *value,
                                      GParamSpec *pspec)
{
  GsdLssSourceGSettingsPrivate *priv =
    gsd_lss_source_gsettings_get_instance_private (GSD_LSS_SOURCE_GSETTINGS (object));

  switch (prop_id)
    {
    case PROP_EXPOSED_SETTINGS:
      g_value_set_boxed (value, priv->exposed_settings);
      break;
    default:
      G_OBJECT_WARN_INVALID_PROPERTY_ID (object, prop_id, pspec);
    }
}

static void
gsd_lss_source_gsettings_set_property (GObject      *object,
                                      guint         prop_id,
                                      const GValue *value,
                                      GParamSpec   *pspec)
{
  GsdLssSourceGSettingsPrivate *priv =
    gsd_lss_source_gsettings_get_instance_private (GSD_LSS_SOURCE_GSETTINGS (object));

  switch (prop_id)
    {
    case PROP_EXPOSED_SETTINGS:
      g_clear_pointer (&priv->exposed_settings, g_hash_table_unref);
      priv->exposed_settings = g_value_dup_boxed (value);
      break;
    default:
      G_OBJECT_WARN_INVALID_PROPERTY_ID (object, prop_id, pspec);
    }
}

static void
gsd_lss_source_gsettings_dispose (GObject *object)
{
  GsdLssSourceGSettingsPrivate *priv =
    gsd_lss_source_gsettings_get_instance_private (GSD_LSS_SOURCE_GSETTINGS (object));
  GHashTableIter iter;
  gpointer settings;

  if (priv->settings != NULL)
    {
      g_hash_table_iter_init (&iter, priv->settings);
      while (g_hash_table_iter_next (&iter, NULL, &settings))
        g_signal_handlers_disconnect_by_data (settings, object);

      g_clear_pointer (&priv->settings, g_hash_table_unref);
    }

  g_clear_pointer (&priv->exposed_settings, g_hash_table_unref);

  G_OBJECT_CLASS (gsd_lss_source_gsettings_parent_class)->dispose (object);
}

static void
gsd_lss_source_gsettings_class_init (GsdLssSourceGSettingsClass *klass)
{
  GObjectClass *object_class = G_OBJECT_CLASS (klass);
  GsdLssSourceClass *source_class = GSD_LSS_SOURCE_CLASS (klass);

  object_class->constructed = gsd_lss_source_gsettings_constructed;
  object_class->get_property = gsd_lss_source_gsettings_get_property;
  object_class->set_property = gsd_lss_source_gsettings_set_property;
  object_class->dispose = gsd_lss_source_gsettings_dispose;

  source_class->collect = gsd_lss_source_gsettings_collect;

  properties[PROP_EXPOSED_SETTINGS] =
    g_param_spec_boxed ("exposed-settings", NULL, NULL,
                        G_TYPE_HASH_TABLE,
                        G_PARAM_READWRITE | G_PARAM_CONSTRUCT_ONLY |
                        G_PARAM_STATIC_STRINGS);

  g_object_class_install_properties (object_class, N_PROPS, properties);
}

static void
gsd_lss_source_gsettings_init (GsdLssSourceGSettings *self)
{
  GsdLssSourceGSettingsPrivate *priv =
    gsd_lss_source_gsettings_get_instance_private (self);

  priv->settings = g_hash_table_new_full (g_str_hash, g_str_equal,
                                          g_free, g_object_unref);
}

/**
 * GsdLssSourceUser:
 *
 * Settings exposed with the "user" strategy, to be applied for the selected
 * user at the login screen. Collection and watching are inherited; the
 * concrete type lets backends identify the user settings payload.
 */
struct _GsdLssSourceUser
{
  GsdLssSourceGSettings parent_instance;
};

G_DEFINE_TYPE (GsdLssSourceUser, gsd_lss_source_user, GSD_TYPE_LSS_SOURCE_GSETTINGS)

static void
gsd_lss_source_user_class_init (GsdLssSourceUserClass *klass)
{
}

static void
gsd_lss_source_user_init (GsdLssSourceUser *self)
{
}

/**
 * gsd_lss_source_user_new:
 * @exposed_settings: (transfer none): parser key names filtered by "user"
 *
 * The source retains a reference to @exposed_settings. The table must not
 * be modified afterwards.
 *
 * Returns: (transfer full): a new user settings source
 */
GsdLssSourceUser *
gsd_lss_source_user_new (GHashTable *exposed_settings)
{
  g_return_val_if_fail (exposed_settings != NULL, NULL);

  return g_object_new (GSD_TYPE_LSS_SOURCE_USER,
                       "exposed-settings", exposed_settings,
                       NULL);
}

/**
 * GsdLssSourceMerge:
 *
 * Settings exposed with the "merge" strategy, to be merged across users by
 * GDM. Collection and watching are inherited; the concrete type lets
 * backends identify the merge settings payload.
 */
struct _GsdLssSourceMerge
{
  GsdLssSourceGSettings parent_instance;
};

G_DEFINE_TYPE (GsdLssSourceMerge, gsd_lss_source_merge, GSD_TYPE_LSS_SOURCE_GSETTINGS)

static void
gsd_lss_source_merge_class_init (GsdLssSourceMergeClass *klass)
{
}

static void
gsd_lss_source_merge_init (GsdLssSourceMerge *self)
{
}

/**
 * gsd_lss_source_merge_new:
 * @exposed_settings: (transfer none): parser key names filtered by "merge"
 *
 * The source retains a reference to @exposed_settings. The table must not
 * be modified afterwards.
 *
 * Returns: (transfer full): a new merge settings source
 */
GsdLssSourceMerge *
gsd_lss_source_merge_new (GHashTable *exposed_settings)
{
  g_return_val_if_fail (exposed_settings != NULL, NULL);

  return g_object_new (GSD_TYPE_LSS_SOURCE_MERGE,
                       "exposed-settings", exposed_settings,
                       NULL);
}
