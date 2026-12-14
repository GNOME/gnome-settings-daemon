/* -*- Mode: C; tab-width: 8; indent-tabs-mode: nil; c-basic-offset: 2 -*-
 *
 * SPDX-FileCopyrightText: 2026 Red Hat, Inc.
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#include <glib/gstdio.h>

#include "gsd-lss-parser.h"
#include "gsd-lss-publisher.h"
#include "gsd-lss-source-file.h"
#include "gsd-lss-source-gsettings.h"

#define TEST_SCHEMA "org.gnome.settings-daemon.lss.test"

static GsdLssSource *
settings_source_new (const char *strategy)
{
  g_autoptr(GsdLssParser) parser = gsd_lss_parser_new ();
  g_autoptr(GHashTable) exposed = gsd_lss_parser_get_exposed_settings (parser, strategy);

  if (g_str_equal (strategy, "user"))
    return GSD_LSS_SOURCE (gsd_lss_source_user_new (exposed));
  return GSD_LSS_SOURCE (gsd_lss_source_merge_new (exposed));
}

static void
async_ready (GObject      *object,
             GAsyncResult *result,
             gpointer      user_data)
{
  GAsyncResult **saved_result = user_data;

  *saved_result = g_object_ref (result);
}

static void
wait_for_result (GAsyncResult **result)
{
  while (*result == NULL)
    g_main_context_iteration (NULL, TRUE);
}

static void
count_signal (guint *count)
{
  (*count)++;
}

static void
wait_for_count (guint *count,
                guint  expected)
{
  while (*count < expected)
    g_main_context_iteration (NULL, TRUE);
}

/* Hold requests until the test completes them, making cancellation predictable. */
G_DECLARE_FINAL_TYPE (TestBackend, test_backend, TEST, BACKEND, GsdLssBackend)

struct _TestBackend
{
  GsdLssBackend parent_instance;
  GQueue requests;
};

G_DEFINE_TYPE (TestBackend, test_backend, GSD_TYPE_LSS_BACKEND)

static gboolean
test_backend_supports_source (GsdLssBackend *backend,
                              GsdLssSource  *source)
{
  return TRUE;
}

static void
test_backend_publish_async (GsdLssBackend       *backend,
                            GsdLssSource        *source,
                            GCancellable        *cancellable,
                            GAsyncReadyCallback  callback,
                            gpointer             user_data)
{
  GTask *task = g_task_new (backend, cancellable, callback, user_data);

  g_queue_push_tail (&TEST_BACKEND (backend)->requests, task);
}

static gboolean
test_backend_publish_finish (GsdLssBackend  *backend,
                             GAsyncResult   *result,
                             GError        **error)
{
  return g_task_propagate_boolean (G_TASK (result), error);
}

static void
test_backend_class_init (TestBackendClass *klass)
{
  GsdLssBackendClass *backend_class = GSD_LSS_BACKEND_CLASS (klass);

  backend_class->supports_source = test_backend_supports_source;
  backend_class->publish_async = test_backend_publish_async;
  backend_class->publish_finish = test_backend_publish_finish;
}

static void
test_backend_init (TestBackend *self)
{
}

static void
complete_publish (TestBackend *backend)
{
  g_autoptr(GTask) task = g_queue_pop_head (&backend->requests);

  g_assert_nonnull (task);
  g_task_return_boolean (task, TRUE);
}

static void
test_settings_source (gconstpointer data)
{
  const char *strategy = data;
  gboolean is_user = g_str_equal (strategy, "user");
  const char *name = is_user ? "text" : "timeout";
  g_autoptr(GSettings) settings = g_settings_new (TEST_SCHEMA);
  g_autoptr(GsdLssSource) source = settings_source_new (strategy);
  g_autoptr(GVariant) payload = NULL;
  g_autoptr(GVariant) keys = NULL;
  g_autoptr(GVariant) value = NULL;
  g_autoptr(GVariant) expected = NULL;
  guint changes = 0;

  g_signal_connect_swapped (source, "changed", G_CALLBACK (count_signal), &changes);
  payload = gsd_lss_source_collect (source);
  g_assert_cmpuint (g_variant_n_children (payload), ==, 0);
  g_clear_pointer (&payload, g_variant_unref);

  if (is_user)
    g_assert_true (g_settings_set_string (settings, name, "hello"));
  else
    g_assert_true (g_settings_set_uint (settings, name, 0));
  wait_for_count (&changes, 1);

  payload = gsd_lss_source_collect (source);
  keys = g_variant_lookup_value (payload, TEST_SCHEMA, G_VARIANT_TYPE_VARDICT);
  g_assert_nonnull (keys);
  g_assert_cmpuint (g_variant_n_children (keys), ==, 1);
  value = g_variant_lookup_value (keys, name, NULL);
  g_assert_nonnull (value);
  expected = g_settings_get_value (settings, name);
  g_assert_true (g_variant_equal (value, expected));

  /* An explicitly set default still contributes nothing. */
  g_clear_pointer (&payload, g_variant_unref);
  g_clear_pointer (&expected, g_variant_unref);
  expected = g_settings_get_default_value (settings, name);
  g_assert_true (g_settings_set_value (settings, name, expected));
  payload = gsd_lss_source_collect (source);
  g_assert_cmpuint (g_variant_n_children (payload), ==, 0);
  g_settings_reset (settings, name);
}

static void
test_monitors_source (void)
{
  g_autoptr(GError) error = NULL;
  g_autofree char *directory = g_dir_make_tmp ("gsd-lss-XXXXXX", &error);
  g_autofree char *path = NULL;
  g_autoptr(GsdLssSourceMonitors) source = NULL;
  g_autoptr(GVariant) payload = NULL;
  const char contents[] = "<monitors version=\"2\"/>";
  const char updated[] = "<monitors version=\"2\"><configuration/></monitors>";
  gconstpointer bytes;
  gsize length;
  guint changes = 0;
  guint next_change;

  g_assert_no_error (error);
  path = g_build_filename (directory, "monitors.xml", NULL);
  source = gsd_lss_source_monitors_new (path);
  g_signal_connect_swapped (source, "changed", G_CALLBACK (count_signal), &changes);
  payload = gsd_lss_source_collect (GSD_LSS_SOURCE (source));
  g_assert_cmpuint (g_variant_n_children (payload), ==, 0);
  g_clear_pointer (&payload, g_variant_unref);

  next_change = changes + 1;
  g_assert_true (g_file_set_contents (path, contents, -1, &error));
  g_assert_no_error (error);
  wait_for_count (&changes, next_change);
  payload = gsd_lss_source_collect (GSD_LSS_SOURCE (source));
  bytes = g_variant_get_fixed_array (payload, &length, 1);
  g_assert_cmpmem (bytes, length, contents, sizeof (contents) - 1);
  g_clear_pointer (&payload, g_variant_unref);

  next_change = changes + 1;
  g_assert_true (g_file_set_contents (path, updated, -1, &error));
  g_assert_no_error (error);
  wait_for_count (&changes, next_change);
  payload = gsd_lss_source_collect (GSD_LSS_SOURCE (source));
  bytes = g_variant_get_fixed_array (payload, &length, 1);
  g_assert_cmpmem (bytes, length, updated, sizeof (updated) - 1);
  g_clear_pointer (&payload, g_variant_unref);

  next_change = changes + 1;
  g_assert_cmpint (g_unlink (path), ==, 0);
  wait_for_count (&changes, next_change);
  payload = gsd_lss_source_collect (GSD_LSS_SOURCE (source));
  g_assert_cmpuint (g_variant_n_children (payload), ==, 0);
  g_clear_object (&source);
  g_assert_cmpint (g_rmdir (directory), ==, 0);
}

static void
test_backend_latest_wins (void)
{
  g_autoptr(TestBackend) backend = g_object_new (test_backend_get_type (), NULL);
  g_autoptr(GsdLssSource) source = settings_source_new ("user");
  g_autoptr(GCancellable) caller = g_cancellable_new ();
  g_autoptr(GAsyncResult) first = NULL;
  g_autoptr(GAsyncResult) second = NULL;
  g_autoptr(GError) error = NULL;
  GTask *request;

  gsd_lss_backend_publish_async (GSD_LSS_BACKEND (backend), source, caller, async_ready, &first);
  gsd_lss_backend_publish_async (GSD_LSS_BACKEND (backend), source, caller, async_ready, &second);
  request = g_queue_peek_head (&backend->requests);
  g_assert_true (g_cancellable_is_cancelled (g_task_get_cancellable (request)));
  g_assert_false (g_cancellable_is_cancelled (caller));
  complete_publish (backend);
  wait_for_result (&first);
  complete_publish (backend);

  wait_for_result (&second);
  g_assert_false (gsd_lss_backend_publish_finish (GSD_LSS_BACKEND (backend), first, &error));
  g_assert_error (error, G_IO_ERROR, G_IO_ERROR_CANCELLED);
  g_clear_error (&error);
  g_assert_true (gsd_lss_backend_publish_finish (GSD_LSS_BACKEND (backend), second, &error));
  g_assert_no_error (error);
}

static void
test_publisher (void)
{
  g_autoptr(TestBackend) backend = g_object_new (test_backend_get_type (), NULL);
  g_autoptr(GsdLssSource) source = settings_source_new ("user");
  g_autoptr(GsdLssPublisher) publisher = NULL;
  guint published = 0;

  publisher = gsd_lss_publisher_new (source, GSD_LSS_BACKEND (backend));
  g_signal_connect_swapped (publisher, "published", G_CALLBACK (count_signal), &published);
  g_assert_cmpuint (backend->requests.length, ==, 1);
  complete_publish (backend);
  wait_for_count (&published, 1);

  gsd_lss_source_emit_changed (source);
  g_assert_cmpuint (backend->requests.length, ==, 1);
  complete_publish (backend);
  wait_for_count (&published, 2);
}

int
main (int argc,
      char **argv)
{
  g_test_init (&argc, &argv, NULL);
  g_test_add_data_func ("/lss/source/user", "user", test_settings_source);
  g_test_add_data_func ("/lss/source/merge", "merge", test_settings_source);
  g_test_add_func ("/lss/source/monitors", test_monitors_source);
  g_test_add_func ("/lss/backend/latest-wins", test_backend_latest_wins);
  g_test_add_func ("/lss/publisher", test_publisher);

  return g_test_run ();
}
