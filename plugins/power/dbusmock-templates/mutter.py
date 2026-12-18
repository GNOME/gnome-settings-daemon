'''mutter proxy mock template
'''

# This program is free software; you can redistribute it and/or modify it under
# the terms of the GNU Lesser General Public License as published by the Free
# Software Foundation; either version 3 of the License, or (at your option) any
# later version.  See http://www.gnu.org/copyleft/lgpl.html for the full text
# of the license.


__author__ = 'Sebastian Wick'
__copyright__ = '(c) 2025 Red Hat Inc.'


import dbus
from dbusmock import MOCK_IFACE, mockobject


BUS_NAME = 'org.gnome.Mutter.DisplayConfig'
MAIN_OBJ = '/org/gnome/Mutter/DisplayConfig'
MAIN_IFACE = 'org.gnome.Mutter.DisplayConfig'
MOCK_IFACE = 'org.gnome.Mutter.DisplayConfig.Mock'
SYSTEM_BUS = False

IDLE_BUS_NAME = 'org.gnome.Mutter.IdleMonitor'
IDLE_OBJ = '/org/gnome/Mutter/IdleMonitor'
IDLE_IFACE = 'org.gnome.Mutter.IdleMonitor'


def add_user_active_watch(self):
    if self.fail_active_watches:
        raise dbus.exceptions.DBusException(
            'Simulated AddUserActiveWatch failure',
            name='org.freedesktop.DBus.Error.Failed',
        )
    self.watch_serial += 1
    self.active_watches.add(self.watch_serial)
    return self.watch_serial


def reset_idletime(self):
    for watch_id in self.active_watches:
        self.EmitSignal(IDLE_IFACE, 'WatchFired', 'u', [watch_id])
    self.active_watches.clear()


@dbus.service.method(MOCK_IFACE, in_signature='b', out_signature='')
def MockEnableIdleMonitor(self, fail_active_watches):
    # Opt in after stopping the real Mutter. Idle watches are recorded but
    # do not fire; activity is explicitly injected through ResetIdletime.
    self.AddObject(IDLE_OBJ, 'org.freedesktop.DBus.ObjectManager', {}, [
        ('GetManagedObjects', '', 'a{oa{sa{sv}}}',
         f"ret = {{'{IDLE_OBJ}/Core': {{'{IDLE_IFACE}': {{}}}}}}"),
    ])
    self.AddObject(IDLE_OBJ + '/Core', IDLE_IFACE, {}, [
        ('GetIdletime', '', 't', 'ret = 0'),
        ('AddIdleWatch', 't', 'u',
         'self.watch_serial += 1; ret = self.watch_serial'),
        ('AddUserActiveWatch', '', 'u', add_user_active_watch),
        ('RemoveWatch', 'u', '', 'self.active_watches.discard(args[0])'),
        ('ResetIdletime', '', '', reset_idletime),
    ])
    monitor = mockobject.objects[IDLE_OBJ + '/Core']
    monitor.watch_serial = 0
    monitor.active_watches = set()
    monitor.fail_active_watches = fail_active_watches
    self.idle_monitor_name = dbus.service.BusName(
        IDLE_BUS_NAME, self.connection, do_not_queue=True,
    )


@dbus.service.method(MOCK_IFACE, in_signature='b', out_signature='')
def MockSetActiveWatchFailure(self, fail):
    mockobject.objects[IDLE_OBJ + '/Core'].fail_active_watches = fail


def _wrap_in_dbus_variant(value):
    dbus_types = [
        dbus.types.ByteArray,
        dbus.types.Int16,
        dbus.types.ObjectPath,
        dbus.types.Struct,
        dbus.types.UInt64,
        dbus.types.Boolean,
        dbus.types.Dictionary,
        dbus.types.Int32,
        dbus.types.Signature,
        dbus.types.UInt16,
        dbus.types.UnixFd,
        dbus.types.Byte,
        dbus.types.Double,
        dbus.types.Int64,
        dbus.types.String,
        dbus.types.UInt32,
    ]
    if isinstance(value, dbus.String):
        return dbus.String(str(value), variant_level=1)
    if isinstance(value, dbus.types.Array) or isinstance(value, dbus.types.Struct):
        return value
    if type(value) in dbus_types:
        return type(value)(value.conjugate(), variant_level=1)
    if isinstance(value, str):
        return dbus.String(value, variant_level=1)
    raise dbus.exceptions.DBusException(f"could not wrap type {type(value)}")


# this is a fixed up version of the dbusmock method which works for Struct types
def UpdateProperties(mock, interface, properties):
    changed_props = {}

    for name, value in properties.items():
        if not interface:
            interface = mock.interface
        if name not in mock.props.get(interface, {}):
            raise dbus.exceptions.DBusException(f"property {name} not found", name=interface + ".NoSuchProperty")

        mock._set_property(interface, name, value)
        changed_props[name] = _wrap_in_dbus_variant(value)

    mock.EmitSignal(dbus.PROPERTIES_IFACE, "PropertiesChanged", "sa{sv}as", [interface, changed_props, []])


def load(mock, parameters):
    mock.serial = 1
    mock.backlights = {}

    mock.AddProperty(MAIN_IFACE, 'Backlight', dbus.Struct(
        (dbus.UInt32(mock.serial), backlights_to_dbus({})),
        signature='uaa{sv}',
    ))
    mock.AddProperty(MAIN_IFACE, 'PowerSaveMode', dbus.Int32(0))
    mock.AddProperty(MAIN_IFACE, 'HasExternalMonitor', True)


def backlights_to_dbus(backlights):
    out = dbus.Array([], signature='a{sv}')
    for connector, backlight in backlights.items():
        b = dbus.Dictionary(backlight.copy(), signature='sv')
        b['connector'] = dbus.String(connector)
        out.append(b)
    return out


@dbus.service.method(
    MAIN_IFACE,
    in_signature='usi',
    out_signature=''
)
def SetBacklight(self, serial, connector, value):
    if serial != self.serial:
        raise dbus.exceptions.DBusException("Invalid backlight serial")

    if not connector in self.backlights:
        raise dbus.exceptions.DBusException("Unknown backlight")

    backlight = self.backlights[connector]

    if value < backlight['min'] or value > backlight['max']:
        raise dbus.exceptions.DBusException("Invalid backlight value")

    backlight['value'] = value

    UpdateProperties(self, MAIN_IFACE, {
        'Backlight': dbus.Struct(
            (dbus.UInt32(self.serial), backlights_to_dbus(self.backlights)),
            signature='uaa{sv}',
            variant_level=1
        ),
    })


@dbus.service.method(
    MOCK_IFACE,
    in_signature='sbiii',
    out_signature='',
)
def MockSetBacklight(self, connector, active, min, max, value):
    self.backlights[connector] = {
        'active': dbus.Boolean(active),
        'min': dbus.Int32(min),
        'max': dbus.Int32(max),
        'value': dbus.Int32(value),
    }

    self.serial += 1
    UpdateProperties(self, MAIN_IFACE, {
        'Backlight': dbus.Struct(
            (dbus.UInt32(self.serial), backlights_to_dbus(self.backlights)),
            signature='uaa{sv}',
            variant_level=1
        ),
    })
