dbus_gdm_sources = gnome.gdbus_codegen(
  'gdm-login-screen-settings',
  'org.gnome.DisplayManager.LoginScreenSettings.xml',
  interface_prefix: 'org.gnome.DisplayManager.',
  namespace: 'Gdm'
)

sources = files(
  'gsd-lss-backend.c',
  'gsd-lss-backend-accounts-service.c',
  'gsd-lss-gdm.c',
  'gsd-lss-manager.c',
  'gsd-lss-parser.c',
  'gsd-lss-publisher.c',
  'gsd-lss-source.c',
  'gsd-lss-source-file.c',
  'gsd-lss-source-gsettings.c',
  'main.c'
)
sources += dbus_gdm_sources + main_helper_sources

deps = plugins_deps + [
  gio_unix_dep
]

if enable_systemd
  sources += files('gsd-lss-backend-homed.c')
  deps += [
    libsystemd_dep,
    json_glib_dep
  ]
endif

executable(
  'gsd-' + plugin_name,
  sources,
  include_directories: [top_inc, common_inc],
  dependencies: deps,
  c_args: cflags,
  install: true,
  install_rpath: gsd_pkglibdir,
  install_dir: gsd_libexecdir
)

install_data(
  'org.gnome.SettingsDaemon.LoginScreenSettings.xml',
  install_dir: join_paths(gsd_datadir, 'dbus-1', 'interfaces')
)

install_symlink(
  'org.gnome.SettingsDaemon.LoginScreenSettings.xml',
  install_dir: join_paths(gsd_datadir, 'accountsservice', 'interfaces'),
  pointing_to: '../../dbus-1/interfaces/org.gnome.SettingsDaemon.LoginScreenSettings.xml'
)

if enable_systemd
  install_data(
    '50-gnome-settings-daemon.conf',
    install_dir: systemd_utildir / 'homed-self-modifiable-blobs.d'
  )
endif

subdir('tests')
