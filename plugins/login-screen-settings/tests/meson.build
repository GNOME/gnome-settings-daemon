schema_dir = meson.current_source_dir() / 'glib-2.0' / 'schemas'

test_schemas = custom_target(
  'lss-test-schemas',
  input: 'glib-2.0/schemas/org.gnome.settings-daemon.lss.test.gschema.xml',
  output: 'gschemas.compiled',
  command: [find_program('glib-compile-schemas'), '--strict', '--targetdir', '@OUTDIR@', schema_dir]
)

test_sources = files(
  '../gsd-lss-parser.c',
  '../gsd-lss-source.c',
  '../gsd-lss-source-gsettings.c',
  '../gsd-lss-source-file.c',
  '../gsd-lss-backend.c',
  '../gsd-lss-backend-accounts-service.c',
  '../gsd-lss-publisher.c'
)
test_deps = [gio_unix_dep]
if enable_systemd
  test_sources += files('../gsd-lss-backend-homed.c')
  test_deps += [libsystemd_dep, json_glib_dep]
endif

test_inc = [top_inc, include_directories('..')]
test_lib = static_library(
  'lss-test',
  test_sources,
  include_directories: test_inc,
  dependencies: test_deps
)

foreach name: ['parser', 'components']
  exe = executable(
    'gsd-lss-test-' + name,
    'test-' + name + '.c',
    link_with: test_lib,
    include_directories: test_inc,
    dependencies: test_deps
  )

  test(
    'lss-' + name,
    exe,
    env: [
      'GSETTINGS_SCHEMA_DIR=' + meson.current_build_dir(),
      'XDG_DATA_DIRS=' + meson.current_source_dir(),
      'GSETTINGS_BACKEND=memory',
      'GIO_USE_VFS=local'
    ],
    depends: test_schemas,
    suite: 'login-screen-settings'
  )
endforeach
