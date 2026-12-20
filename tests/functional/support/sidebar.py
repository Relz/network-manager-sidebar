"""Drive the build-tree CLI and observe its GUI from outside the process."""

import os
import select
import subprocess
from dataclasses import dataclass
from pathlib import Path

import dbus

from . import GTK_DRIVER
from .desktop import Accessibility, owner_pid, stop, wait_for

APP_ID = "dev.relz.NmSidebar"


@dataclass
class Control:
    index: int
    role: str
    name: str
    parent: str
    detail: str
    tooltip: str
    state: str
    enabled: bool


class Sidebar:
    def __init__(self, build, env, session, log):
        self.cli = build / "nm-sidebar"
        self.env = env
        self.socket = Path(self.env["XDG_RUNTIME_DIR"]) / "nm-sidebar.sock"
        self.session = session
        self.ui = Accessibility(session)
        self.log = log
        self.process = None
        self.app = None
        self.events = []
        self.controls = []

    def assert_stopped(self):
        assert not self.session.name_has_owner(APP_ID)
        assert not self.socket.exists()

    def launch(self):
        self.assert_stopped()
        # With no listener, the CLI execs its sibling GUI and stays alive.
        self.process = subprocess.Popen(
            [self.cli, "--show"], env=self.env, stdout=self.log, stderr=self.log
        )

    def open(self):
        self.assert_stopped()
        self.process = subprocess.Popen(
            [self.cli.parent / GTK_DRIVER, "show"],
            env=self.env,
            stdin=subprocess.PIPE,
            stdout=subprocess.PIPE,
            stderr=self.log,
        )
        self.wait_for_instance()
        self.expect("Networking", "switch")

    def request(self, command):
        self.process.stdin.write((command + "\n").encode())
        self.process.stdin.flush()
        data = bytearray()
        while not (data == b".\n" or data.endswith(b"\n.\n")):
            if not select.select([self.process.stdout], [], [], 5)[0]:
                raise AssertionError("GTK driver timed out")
            chunk = os.read(self.process.stdout.fileno(), 65536)
            assert chunk, "GTK driver exited"
            data.extend(chunk)
        return data[:-2].decode().splitlines()

    def inspect(self):
        self.controls = []
        for index, line in enumerate(self.request("inspect")):
            *fields, enabled = line.split("\t")
            self.controls.append(Control(index, *fields, enabled == "1"))
        return self.controls

    def find(self, name, role="row", **attrs):
        for control in self.inspect():
            if (
                control.name == name
                and control.role == role
                and all(getattr(control, key) == value for key, value in attrs.items())
            ):
                return control

    def wait(self, probe, description, timeout=7):
        try:
            return wait_for(self.process, probe, description, timeout)
        except AssertionError:
            print("Last GUI snapshot:", *self.controls, sep="\n")
            print("Events:", self.events)
            raise

    def expect(self, name, role="row", **attrs):
        return self.wait(lambda: self.find(name, role, **attrs), f"{role} {name!r} {attrs}")

    def absent(self, name, role="row", **attrs):
        self.wait(lambda: self.find(name, role, **attrs) is None, f"{role} {name!r} to disappear")

    def click(self, name, role="row", value="", **attrs):
        def try_activate():
            control = self.find(name, role, enabled=True, **attrs)
            return control and self.request(f"{control.index} {value}") == ["ok"]

        self.wait(try_activate, f"activation of {role} {name!r} {attrs}")

    def respond(self, heading, action):
        self.expect(heading, "dialog")
        self.click(action, "button", parent=heading)
        self.absent(heading, "dialog")

    def choose(self, title, path=None):
        if path:
            self.click(title, "chooser", str(path))
            self.click(title, "chooser", "accept", detail=str(path))
        else:
            self.click(title, "chooser", "cancel")
        self.absent(title, "chooser")

    def history(self):
        self.events.extend(self.request("events"))
        return self.events

    def message(self, text):
        self.wait(lambda: any(text in event for event in self.history()), f"message {text!r}")

    def no_success(self, name):
        for event in self.history():
            assert event != f"active: {name}"
            assert f" connected: {name}" not in event
            assert f" activated: {name}" not in event
            assert event != f"Activated AmneziaWG tunnel {name}"

    def invoke(self, *args):
        subprocess.run(
            [self.cli, *args], env=self.env, stdout=self.log, stderr=self.log, timeout=6, check=True
        )

    def wait_for_instance(self):
        wait_for(self.process, self.socket.is_socket, "sidebar command socket")
        apps = wait_for(self.process, self.ui.applications, "GTK accessibility registration")
        assert len(apps) == 1
        self.app = apps[0]
        self.assert_single_instance()

    def assert_single_instance(self):
        assert self.process.poll() is None
        assert self.ui.applications() == [self.app]
        assert owner_pid(self.session, APP_ID) == self.process.pid
        assert owner_pid(self.ui.bus, self.app[0]) == self.process.pid

    def wait_visible(self, profile):
        def ready():
            windows = self.ui.windows(self.app)
            if len(windows) != 1:
                return False
            try:
                controls = self.ui.controls(windows[0])
            except dbus.DBusException as error:
                if error.get_dbus_name() in (
                    "org.freedesktop.DBus.Error.UnknownObject",
                    "org.freedesktop.DBus.Error.UnknownMethod",
                ):
                    return False  # row replaced during the walk
                raise
            return ("list item", profile) in controls and any(
                role == "switch" for role, _ in controls
            )

        wait_for(self.process, ready, f"visible networking switch and {profile} row")
        self.assert_single_instance()

    def wait_hidden(self):
        wait_for(self.process, lambda: not self.ui.windows(self.app), "hidden sidebar")
        self.assert_single_instance()

    def close(self):
        try:
            if self.process is not None and self.process.poll() is None:
                try:
                    self.invoke("--quit")
                    assert self.process.wait(timeout=5) == 0
                finally:
                    stop(self.process)
        finally:
            if self.process and self.process.stdin:
                self.process.stdin.close()
                self.process.stdout.close()
            self.ui.bus.close()
