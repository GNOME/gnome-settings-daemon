/* -*- Mode: C; tab-width: 8; indent-tabs-mode: nil; c-basic-offset: 2 -*-
 *
 * SPDX-FileCopyrightText: 2026 Red Hat, Inc.
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "gsd-lss-parser.h"

#define TEST_SCHEMA "org.gnome.settings-daemon.lss.test"

static void
test_exposed_settings (void)
{
  g_autoptr(GsdLssParser) parser = gsd_lss_parser_new ();
  g_autoptr(GHashTable) user = NULL;
  g_autoptr(GHashTable) merge = NULL;
  GPtrArray *keys;

  user = gsd_lss_parser_get_exposed_settings (parser, "user");
  g_assert_cmpuint (g_hash_table_size (user), ==, 1);
  keys = g_hash_table_lookup (user, TEST_SCHEMA);
  g_assert_nonnull (keys);
  g_assert_cmpuint (keys->len, ==, 1);
  g_assert_cmpstr (g_ptr_array_index (keys, 0), ==, "text");

  merge = gsd_lss_parser_get_exposed_settings (parser, "merge");
  g_assert_cmpuint (g_hash_table_size (merge), ==, 1);
  keys = g_hash_table_lookup (merge, TEST_SCHEMA);
  g_assert_nonnull (keys);
  g_assert_cmpuint (keys->len, ==, 1);
  g_assert_cmpstr (g_ptr_array_index (keys, 0), ==, "timeout");
}

int
main (int argc,
      char **argv)
{
  g_test_init (&argc, &argv, NULL);
  g_test_add_func ("/lss/parser/exposed-settings", test_exposed_settings);

  return g_test_run ();
}
