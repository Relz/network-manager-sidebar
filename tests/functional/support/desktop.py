"""A fresh Wayland desktop with no access to the user's session services."""

import os
import shlex
import subprocess
import sys
import time
from contextlib import contextmanager
from dataclasses import dataclass
from pathlib import Path
from tempfile import TemporaryDirectory
from unittest.mock import patch

import dbus
from dbusmock import BusType, PrivateDBus

from ..mocks import MOCKS_DIR


@dataclass
class Desktop:
    system: PrivateDBus
    session: PrivateDBus
    env: dict[str, str]

    @property
    def display(self):
        return Path(self.env["XDG_RUNTIME_DIR"]) / self.env["WAYLAND_DISPLAY"]


def wait_for(process, probe, description, timeout=10):
    deadline = time.monotonic() + timeout
    while time.monotonic() < deadline:
        if process.poll() is not None:
            raise AssertionError(f"{process.args} exited early: {process.returncode}")
        result = probe()
        if result:
            return result
        time.sleep(0.05)
    raise AssertionError(f"Timed out waiting for {description}")


def stop(process):
    if process.poll() is None:
        process.terminate()
        try:
            process.wait(timeout=3)
        except subprocess.TimeoutExpired:
            process.kill()
            process.wait()


@contextmanager
def private_desktop(logs):
    if os.geteuid() == 0:
        raise RuntimeError("Run the desktop tests as an unprivileged user")

    # Use a short, mode-0700 path for Wayland, AT-SPI and the command socket.
    with TemporaryDirectory(prefix="nm-bdd-") as home:
        (Path(home) / ".bdd-root").touch()
        # A NetworkManager refresh can replace a switch mid-animation.
        settings = Path(home) / ".config/gtk-4.0/settings.ini"
        settings.parent.mkdir(parents=True)
        settings.write_text("[Settings]\ngtk-enable-animations=false\n")
        # Always intercept editor launches, including unexpected ones.
        editor = Path(home) / "nm-connection-editor"
        script = MOCKS_DIR / "editor_mock.py"
        editor.write_text(f'#!/bin/sh\nexec {shlex.join([sys.executable, str(script)])} "$@"\n')
        editor.chmod(0o700)

        def display():
            for path in Path(home).glob("wayland-*"):
                if path.is_socket():
                    return path.name

        env = {
            "HOME": home,
            "PATH": home + os.pathsep + os.environ["PATH"],
            "LC_ALL": "C.UTF-8",
            "XDG_RUNTIME_DIR": home,
            "BDD_RUNTIME": str(Path(home) / "run/nm-sidebar/amneziawg"),
            "WLR_BACKENDS": "headless",
            "WLR_RENDERER": "pixman",
            "WLR_LIBINPUT_NO_DEVICES": "1",
            "GDK_BACKEND": "wayland",
            "GSK_RENDERER": "cairo",
            "GTK_A11Y": "atspi",
            "GSETTINGS_BACKEND": "memory",
        }
        # PrivateDBus sets DBUS_*_BUS_ADDRESS. Restore the entire environment
        # on teardown, including when a daemon fails to start.
        with (
            patch.dict(os.environ, env, clear=True),
            PrivateDBus(BusType.SYSTEM) as system,
            PrivateDBus(BusType.SESSION) as session,
            (logs / "sway.log").open("w") as log,
        ):
            session.enable_service("org.a11y.Bus")
            config = Path(home) / "sway.conf"
            config.write_text("xwayland disable\nswaybg_command -\noutput * mode 1280x800\n")
            sway = subprocess.Popen(["sway", "-c", config], stdout=log, stderr=log)
            try:
                os.environ["WAYLAND_DISPLAY"] = wait_for(sway, display, "Sway display")
                yield Desktop(system, session, os.environ.copy())
            finally:
                stop(sway)


def owner_pid(bus, name):
    return bus.call_blocking(
        dbus.BUS_DAEMON_NAME,
        dbus.BUS_DAEMON_PATH,
        dbus.BUS_DAEMON_IFACE,
        "GetConnectionUnixProcessID",
        "s",
        (name,),
        timeout=2,
    )


class Accessibility:
    """Query GTK directly on this desktop's accessibility bus."""

    def __init__(self, session):
        launcher = session.get_object("org.a11y.Bus", "/org/a11y/bus")
        address = launcher.GetAddress(dbus_interface="org.a11y.Bus", timeout=5)
        self.bus = dbus.bus.BusConnection(address)
        self.registry = self.bus.get_object(
            "org.a11y.atspi.Registry", "/org/a11y/atspi/accessible/root"
        )

    def applications(self):
        return self.registry.GetChildren(dbus_interface="org.a11y.atspi.Accessible", timeout=2)

    def windows(self, app):
        # GTK exposes just the visible top-levels as children of its root.
        root = self.bus.get_object(*app, introspect=False)
        return root.GetChildren(dbus_interface="org.a11y.atspi.Accessible", timeout=2)

    def controls(self, window):
        # GTK creates accessible children lazily. Walk the visible window on
        # each observation, since a refresh can replace the entire wired list.
        interface = "org.a11y.atspi.Accessible"
        pending = [window]
        controls = set()
        while pending:
            obj = self.bus.get_object(*pending.pop(), introspect=False)
            role = obj.GetRoleName(dbus_interface=interface, timeout=2)
            if role in ("switch", "list item"):
                name = obj.Get(interface, "Name", dbus_interface=dbus.PROPERTIES_IFACE, timeout=2)
                controls.add((role, name))
            pending.extend(obj.GetChildren(dbus_interface=interface, timeout=2))
        return controls
