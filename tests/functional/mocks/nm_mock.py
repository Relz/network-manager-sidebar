"""Additional methods loaded into the private python-dbusmock process.

The stock template completes activation synchronously and disconnects every
device on deactivation. Here each activation has its own lifetime and target.
"""

import time
from pathlib import Path

import dbus
from dbusmock import MOCK_IFACE, get_object
from dbusmock.templates import networkmanager as nm

VPN = nm.MANAGER_IFACE + ".VPN.Connection"
ACTIVE = nm.ACTIVE_CONNECTION_IFACE
WIFI = "802-11-wireless"
WIRED = "802-3-ethernet"
ACTIVATING, ACTIVATED, DEACTIVATED = 1, 2, 4


def load(mock, parameters):
    manager = get_object(nm.MANAGER_OBJ)
    manager.serial = 0
    manager.AddMethods(
        nm.MANAGER_IFACE,
        [
            ("ActivateConnection", "ooo", "o", activate),
            ("AddAndActivateConnection", "a{sa{sv}}oo", "oo", add_activate),
            ("DeactivateConnection", "o", "", deactivate),
            ("Enable", "b", "", enable),
        ],
    )
    manager.AddMethod(dbus.PROPERTIES_IFACE, "Set", "ssv", "", set_property)
    get_object(nm.SETTINGS_OBJ).AddMethod(
        nm.SETTINGS_IFACE, "AddConnection", "a{sa{sv}}", "o", save
    )


def save(settings, data):
    # Avoid the template's automatic activation on the first device.
    auto = data["connection"].get("autoconnect", True)
    data["connection"]["autoconnect"] = False
    path = nm.SettingsAddConnection(settings, data)
    obj = get_object(path)
    obj.settings["connection"]["autoconnect"] = auto
    obj.AddMethod(nm.CSETTINGS_IFACE, "GetSettings", "", "a{sa{sv}}", public_settings)
    return dbus.ObjectPath(path)


def public_settings(profile):
    # GetSettings omits credentials but retains empty sections such as wireguard.
    return {
        name: {k: v for k, v in fields.items() if k not in ("psk", "private-key", "secrets")}
        for name, fields in profile.settings.items()
    }


@dbus.service.method(MOCK_IFACE, in_signature="o", out_signature="a{sa{sv}}")
def GetStoredSettings(self, path):
    """Allow test assertions to compare the complete saved profile."""
    return get_object(path).settings


def gate(action):
    home = Path.home()
    if (home / f"deny-{action}").exists():
        raise dbus.DBusException("Permission denied", name=nm.MANAGER_IFACE + ".PermissionDenied")
    hold = home / "delay"
    if hold.exists():
        (home / "waiting").touch()
        deadline = time.monotonic() + 5
        while hold.exists():
            if time.monotonic() > deadline:
                raise RuntimeError("Test did not release the delayed reply")
            time.sleep(0.01)


@dbus.service.method(MOCK_IFACE, in_signature="o", out_signature="")
def PrepareDevice(self, path):
    device = get_object(path)
    device.AddMethod(nm.DEVICE_IFACE, "Disconnect", "", "", disconnect)
    if nm.WIRELESS_DEVICE_IFACE in device.props:
        device.AddProperty(nm.WIRELESS_DEVICE_IFACE, "ActiveAccessPoint", dbus.ObjectPath("/"))
        device.AddMethod(nm.WIRELESS_DEVICE_IFACE, "RequestScan", "a{sv}", "", scan)


def scan(device, options):
    marker = Path.home() / "broadcast"
    if marker.exists():
        name = marker.read_text()
        marker.unlink()
        nm.AddAccessPoint(
            device, device.path, "scan", name, "02:00:00:00:00:42", 2, 2412, 54000, 90, 0x188
        )


def disconnect(device):
    gate("disconnect")
    finish(device.Get(nm.DEVICE_IFACE, "ActiveConnection"), 2)


def deactivate(manager, path):
    gate("disconnect")
    finish(path, 2)


def enable(manager, enabled):
    if not enabled:
        for path in list(manager.Get(nm.MANAGER_IFACE, "ActiveConnections")):
            finish(path, 2)
    nm.set_networking_enabled(manager, enabled)


def set_property(manager, interface, key, value):
    if key == "WirelessEnabled" and not value:
        for path in list(manager.Get(nm.MANAGER_IFACE, "ActiveConnections")):
            if get_object(path).Get(ACTIVE, "Type") == WIFI:
                finish(path, 2)
    manager.Set(interface, key, value)


def add_activate(manager, data, device, specific):
    if not data and specific == "/":
        iface = get_object(device).Get(nm.DEVICE_IFACE, "Interface")
        data = {
            "connection": {"type": WIRED, "id": f"Wired {iface}", "interface-name": iface},
            WIRED: {},
            "ipv4": {"method": "auto"},
            "ipv6": {"method": "auto"},
        }
    path = save(get_object(nm.SETTINGS_OBJ), data)
    dev = get_object(device)
    available = dev.Get(nm.DEVICE_IFACE, "AvailableConnections")
    available.append(path)
    dev.Set(nm.DEVICE_IFACE, "AvailableConnections", available)
    return path, activate(manager, path, device, specific)


def activate(manager, profile, device, specific):
    gate("connect")
    return start(manager, profile, device, specific, False)


@dbus.service.method(MOCK_IFACE, in_signature="ooo", out_signature="o")
def StartExternal(self, profile, device, specific):
    return start(get_object(nm.MANAGER_OBJ), profile, device, specific, True)


def start(manager, profile, device, specific, external):
    info = get_object(profile).settings["connection"]
    kind = info["type"]
    connected = external or kind == WIRED
    devices = dbus.Array([], signature="o")
    if device != "/":
        dev = get_object(device)
        if kind == WIFI and specific == "/":
            # The sidebar asks NetworkManager to choose a matching BSSID.
            ssid = get_object(profile).settings[WIFI]["ssid"]
            specific = next(
                ap
                for ap in dev.Get(nm.WIRELESS_DEVICE_IFACE, "AccessPoints")
                if bytes(get_object(ap).Get(nm.ACCESS_POINT_IFACE, "Ssid")) == bytes(ssid)
            )
        old = dev.Get(nm.DEVICE_IFACE, "ActiveConnection")
        if old != "/":
            finish(old, 2)
        devices.append(dbus.ObjectPath(device))
    manager.serial += 1
    path = dbus.ObjectPath(f"{nm.MANAGER_OBJ}/ActiveConnection/{manager.serial}")
    manager.AddObject(
        path,
        ACTIVE,
        {
            "Connection": dbus.ObjectPath(profile),
            "Devices": devices,
            "SpecificObject": dbus.ObjectPath(specific),
            "Type": kind,
            "Id": info["id"],
            "Uuid": info["uuid"],
            "Default": kind == WIRED,
            "Vpn": kind == "vpn",
            "State": dbus.UInt32(ACTIVATED if connected else ACTIVATING),
        },
        [],
    )
    if kind == "vpn":
        get_object(path).AddProperty(VPN, "VpnState", dbus.UInt32(5 if connected else 1))
    manager.object_manager_emit_added(path)
    for dev_path in devices:
        if kind == WIFI:
            dev.Set(nm.WIRELESS_DEVICE_IFACE, "ActiveAccessPoint", dbus.ObjectPath(specific))
        if connected:
            nm.SetDeviceActive(manager, dev_path, path)
        else:
            dev.Set(nm.DEVICE_IFACE, "ActiveConnection", path)
            dev.Set(nm.DEVICE_IFACE, "State", dbus.UInt32(nm.DeviceState.PREPARE))
    current = manager.Get(nm.MANAGER_IFACE, "ActiveConnections")
    current.append(path)
    manager.Set(nm.MANAGER_IFACE, "ActiveConnections", current)
    return path


@dbus.service.method(MOCK_IFACE, in_signature="ou", out_signature="")
def Finish(self, path, reason):
    finish(path, reason)


def finish(path, reason):
    manager = get_object(nm.MANAGER_OBJ)
    obj = get_object(path)
    state = dbus.UInt32(DEACTIVATED if reason else ACTIVATED)
    if VPN in obj.props:
        vpn_state = dbus.UInt32(5 if not reason else 7 if reason == 2 else 6)
        obj.EmitSignal(VPN, "VpnStateChanged", "uu", [vpn_state, reason])
        obj.Set(VPN, "VpnState", vpn_state)
    obj.EmitSignal(ACTIVE, "StateChanged", "uu", [state, reason or 1])
    obj.Set(ACTIVE, "State", state)
    for dev in obj.Get(ACTIVE, "Devices"):
        if not reason:
            nm.SetDeviceActive(manager, dev, path)
        else:
            nm.SetDeviceDisconnected(manager, dev)
            if obj.Get(ACTIVE, "Type") == WIFI:
                get_object(dev).Set(
                    nm.WIRELESS_DEVICE_IFACE, "ActiveAccessPoint", dbus.ObjectPath("/")
                )
    if reason:
        current = manager.Get(nm.MANAGER_IFACE, "ActiveConnections")
        current.remove(path)
        manager.Set(nm.MANAGER_IFACE, "ActiveConnections", current)
        manager.object_manager_emit_removed(path)
        manager.RemoveObject(path)
