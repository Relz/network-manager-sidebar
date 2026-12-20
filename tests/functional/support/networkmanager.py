"""Network state owned entirely by the private D-Bus mock."""

import base64
import secrets
from pathlib import Path

import dbus
from dbusmock import MOCK_IFACE, OBJECT_MANAGER_IFACE
from dbusmock.templates import networkmanager as nm

from ..mocks import MOCKS_DIR
from ..mocks.nm_mock import ACTIVATED, ACTIVATING, ACTIVE, WIFI, WIRED

INTERFACE_FLAG_CARRIER = 0x10000  # NM_DEVICE_INTERFACE_FLAG_CARRIER
KINDS = {"Wi-Fi": WIFI, "VPN": "vpn", "WireGuard": "wireguard", "Ethernet": WIRED}
PLUGIN = "org.freedesktop.NetworkManager.test"


def key():
    return base64.b64encode(secrets.token_bytes(32)).decode()


def profile_data(kind, name, iface=None, password=None, plugin=PLUGIN):
    connection = {"id": name, "type": KINDS[kind], "autoconnect": False}
    if iface:
        connection["interface-name"] = iface
    result = {"connection": connection}
    if kind == "Wi-Fi":
        result[WIFI] = {"mode": "infrastructure", "ssid": dbus.ByteArray(name.encode())}
        result[WIFI + "-security"] = {
            "key-mgmt": "wpa-psk",
            "psk": password or secrets.token_hex(10),
        }
    elif kind == "VPN":
        result["vpn"] = {"service-type": plugin}
    elif kind == "WireGuard":
        connection["interface-name"] = "wg0"
        result["wireguard"] = {"private-key": key()}
    else:
        result[WIRED] = {}
        result["ipv4"] = {"method": "auto"}
        result["ipv6"] = {"method": "auto"}
    return result


class NetworkManager:
    def __init__(self, bus, server):
        self.bus = bus
        self.root = server.obj
        self.mock = dbus.Interface(self.root, MOCK_IFACE)
        self.mock.AddTemplate(str(MOCKS_DIR / "nm_mock.py"), {})
        self.settings = self.interface(nm.SETTINGS_OBJ, nm.SETTINGS_IFACE)
        self.wifi = None
        self.ports = {}
        self.aps = {}
        self.original = {}
        self.started = {}
        self.password = secrets.token_hex(10)
        self.home = Path.home()

    def interface(self, path, interface):
        return dbus.Interface(self.bus.get_object(nm.BUS_NAME, path), interface)

    def calls(self, method, path=nm.MANAGER_OBJ):
        return [list(args) for _, args in self.interface(path, MOCK_IFACE).GetMethodCalls(method)]

    def objects(self):
        return self.root.GetManagedObjects(dbus_interface=OBJECT_MANAGER_IFACE)

    def manager(self, key):
        return self.objects()[nm.MANAGER_OBJ][nm.MANAGER_IFACE][key]

    def set_manager(self, key, enabled):
        self.mock.SetProperty(nm.MANAGER_OBJ, nm.MANAGER_IFACE, key, enabled)

    def ethernet(self, index=1):
        if index in self.ports:
            return self.ports[index]
        iface = f"eth{index}"
        device = self.mock.AddEthernetDevice(str(index), iface, nm.DeviceState.DISCONNECTED)
        self.ports[index] = device
        self.mock.PrepareDevice(device)
        # libnm reads carrier from InterfaceFlags, absent from the stock template.
        self.interface(device, MOCK_IFACE).AddProperty(
            nm.DEVICE_IFACE, "InterfaceFlags", dbus.UInt32(0)
        )
        self.carrier(True, index)
        return device

    def carrier(self, present, index=1):
        device = self.ports[index]
        current = self.objects()[device][nm.DEVICE_IFACE]["ActiveConnection"]
        if not present and current != "/":
            self.mock.Finish(current, 3)
        self.mock.SetProperty(device, nm.DEVICE_IFACE + ".Wired", "Carrier", present)
        flags = INTERFACE_FLAG_CARRIER if present else 0
        self.mock.SetProperty(device, nm.DEVICE_IFACE, "InterfaceFlags", dbus.UInt32(flags))

    def adapter(self):
        if not self.wifi:
            self.wifi = self.mock.AddWiFiDevice("wifi", "wlan0", nm.DeviceState.DISCONNECTED)
            self.mock.PrepareDevice(self.wifi)
        return self.wifi

    def broadcast(self, name="Test WiFi"):
        if name not in self.aps:
            n = len(self.aps) + 1
            path = self.mock.AddAccessPoint(
                self.adapter(), str(n), name, f"02:00:00:00:00:{n:02x}", 2, 2412, 54000, 90, 0x188
            )
            self.mock.SetProperty(path, nm.ACCESS_POINT_IFACE, "WpaFlags", dbus.UInt32(0))
            self.aps[name] = path
        return self.aps[name]

    def assert_compatible(self, name):
        objects = self.objects()
        device = objects[self.wifi][nm.DEVICE_IFACE]
        ((path, settings),) = self.matching(name).items()
        assert device["Managed"] and path in device["AvailableConnections"]
        ap = objects[self.aps[name]][nm.ACCESS_POINT_IFACE]
        assert settings[WIFI]["ssid"] == ap["Ssid"]
        assert settings[WIFI + "-security"]["psk"] == self.password
        assert ap["RsnFlags"] & 0x100  # NM_802_11_AP_SEC_KEY_MGMT_PSK

    def observed(self):
        objects = self.objects()
        aps = objects[self.wifi][nm.WIRELESS_DEVICE_IFACE]["AccessPoints"]
        return [bytes(objects[path][nm.ACCESS_POINT_IFACE]["Ssid"]).decode() for path in aps]

    def add(self, kind, name, *, active=False, index=1, auto=False, plugin=PLUGIN):
        device = "/"
        if kind == "Ethernet":
            device = self.ethernet(index)
        elif kind == "Wi-Fi":
            device = self.adapter()
        iface = f"eth{index}" if kind == "Ethernet" else None
        data = profile_data(kind, name, iface, self.password, plugin)
        data["connection"]["autoconnect"] = auto
        if auto:
            # The competing wired profile would win by recency unless the
            # sidebar remembered the UUID of the profile it disconnected.
            data["connection"]["timestamp"] = dbus.UInt64(1)
        path = self.settings.AddConnection(data)
        if device != "/":
            available = self.objects()[device][nm.DEVICE_IFACE]["AvailableConnections"]
            available.append(dbus.ObjectPath(path))
            self.mock.SetProperty(device, nm.DEVICE_IFACE, "AvailableConnections", available)
        if active:
            specific = self.broadcast(name) if kind == "Wi-Fi" else "/"
            self.started[name] = self.mock.StartExternal(path, device, specific)
        self.original[name] = self.saved()[path]
        return path

    def add_active_ethernet(self, index, name):
        self.add("Ethernet", name, active=True, index=index)

    def saved(self):
        return {
            path: self.mock.GetStoredSettings(path)
            for path in self.settings.ListConnections()
        }

    def matching(self, name):
        return {p: s for p, s in self.saved().items() if s["connection"]["id"] == name}

    def update(self, path, data):
        self.interface(path, nm.CSETTINGS_IFACE).Update(data)

    def active_uuids(self):
        objects = self.objects()
        return [
            objects[p][ACTIVE]["Uuid"]
            for p in objects[nm.MANAGER_OBJ][nm.MANAGER_IFACE]["ActiveConnections"]
        ]

    def unchanged(self, name):
        assert list(self.matching(name).values()) == [self.original[name]]

    def active(self, name, state=ACTIVATED):
        objects = self.objects()
        for path in objects[nm.MANAGER_OBJ][nm.MANAGER_IFACE]["ActiveConnections"]:
            info = objects[path][ACTIVE]
            if info["Id"] == name and (state is None or info["State"] == state):
                return path

    def preserved(self, name):
        self.unchanged(name)
        assert self.active(name) == self.started[name]
        for device in self.objects()[self.started[name]][ACTIVE]["Devices"]:
            assert self.objects()[device][nm.DEVICE_IFACE]["ActiveConnection"] == self.started[name]

    def complete(self, name, reason=0):
        path = self.active(name, ACTIVATING)
        assert path, f"No pending activation of {name}"
        self.mock.Finish(path, reason)

    def snapshot(self):
        """Read back live activation identities, device associations and saved settings."""
        objects = self.root.GetManagedObjects(dbus_interface=OBJECT_MANAGER_IFACE)
        manager = objects[nm.MANAGER_OBJ][nm.MANAGER_IFACE]
        assert manager["NetworkingEnabled"]
        saved = objects[nm.SETTINGS_OBJ][nm.SETTINGS_IFACE]["Connections"]
        result = {}
        for path in manager["ActiveConnections"]:
            active = objects[path][nm.ACTIVE_CONNECTION_IFACE]
            assert active["State"] == ACTIVATED
            assert active["Devices"]
            for device in active["Devices"]:
                properties = objects[device][nm.DEVICE_IFACE]
                assert properties["State"] == nm.DeviceState.ACTIVATED
                assert properties["ActiveConnection"] == path
            profile = active["Connection"]
            assert profile in saved
            settings = self.mock.GetStoredSettings(profile)
            assert settings["connection"]["uuid"] == active["Uuid"]
            result[path] = (profile, active["Devices"], settings)
        assert result, "Expected an active connection"
        return result
