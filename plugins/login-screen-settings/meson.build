dbus_gdm_sources = gnome.gdbus_codegen(
  'gdm-login-screen-settings',
  'org.gnome.DisplayManager.LoginScreenSettings.xml',
  interface_prefix: 'org.gnome.DisplayManager.',
  namespace: 'Gdm'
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
