"""Private nm-connection-editor stand-in, launched by the real editor session."""

import argparse
import configparser
import json
import os
import sys
import time
from pathlib import Path

import dbus
from dbusmock.templates import networkmanager as nm

# The sidebar launches this script outside pytest. Put tests/ on its import path.
sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from functional.support.networkmanager import KINDS, profile_data


def open_profile(args, bus, settings):
    if args.edit:
        for path in settings.ListConnections():
            obj = dbus.Interface(bus.get_object(nm.BUS_NAME, path), nm.CSETTINGS_IFACE)
            data = obj.GetSettings()
            if data["connection"]["uuid"] == args.edit:
                return obj, data
        raise ValueError("Unknown profile UUID")
    if args.source:
        config = configparser.ConfigParser()
        with open(args.source) as stream:
            config.read_file(stream)
        name = Path(args.source).stem
        data = profile_data("WireGuard", name)
        data["connection"]["interface-name"] = name
        data["wireguard"]["private-key"] = config["Interface"]["PrivateKey"]
        data["wireguard"]["listen-port"] = dbus.UInt32(config.getint("Interface", "ListenPort"))
        return None, data
    kind = next(k for k, value in KINDS.items() if value == args.type)
    return None, profile_data(kind, "Untitled")


def main():
    home = Path.home()
    if os.geteuid() == 0 or not (home / ".bdd-root").is_file():
        raise RuntimeError("The editor stand-in requires the private test desktop")
    parser = argparse.ArgumentParser()
    action = parser.add_mutually_exclusive_group(required=True)
    action.add_argument("--create", action="store_true")
    action.add_argument("--edit")
    action.add_argument("--import", dest="source")
    parser.add_argument("--type")
    args = parser.parse_args()
    session = dbus.bus.BusConnection(os.environ["DBUS_SESSION_BUS_ADDRESS"])
    session.request_name("org.gnome.nm_connection_editor")
    bus = dbus.bus.BusConnection(os.environ["DBUS_SYSTEM_BUS_ADDRESS"])
    settings = dbus.Interface(bus.get_object(nm.BUS_NAME, nm.SETTINGS_OBJ), nm.SETTINGS_IFACE)
    obj, data = open_profile(args, bus, settings)
    info = dict(data["connection"])
    info.update(source=args.source, port=data.get("wireguard", {}).get("listen-port"))
    tmp = home / "opening"
    tmp.write_text(json.dumps(info))
    tmp.rename(home / "opened")
    response = home / "response"
    deadline = time.monotonic() + 20
    while not response.exists():
        if not home.exists() or time.monotonic() > deadline:
            return 1
        time.sleep(0.02)
    save, name = json.loads(response.read_text())
    response.unlink()
    if name:
        data["connection"]["id"] = name
    if save:
        if obj:
            obj.Update(data)
        else:
            settings.AddConnection(data)
    (home / "opened").unlink()
    return 0


if __name__ == "__main__":
    sys.exit(main())
