"""Test the installed AmneziaWG service through the guest's system bus."""

import json
import os
import pwd
import subprocess
import time
from contextlib import ExitStack
from pathlib import Path

import pytest

BUS = "dev.relz.NmSidebar.AmneziaWG"
OBJECT = "/dev/relz/NmSidebar/AmneziaWG"
RUNTIME = Path("/run/nm-sidebar/amneziawg")
LINKS = Path("/sys/class/net")
RESOLVER = "systemd-resolved.service"
DNS = "192.0.2.53"

# Public capabilities and helper exit status from src/amneziawg/amneziawg.h.
REQUIRED_TOOLS = 1 | 2  # Helper and awg-quick
DNS_BACKEND_UNAVAILABLE = 27


def run(*args):
    result = subprocess.run(args, text=True, stdout=subprocess.PIPE, timeout=60, check=True)
    return result.stdout.strip()


def call(destination, path, interface, method, *args, reply_signature):
    reply = json.loads(
        run("busctl", "--system", "--json=short", "call", destination, path, interface, method, *args)
    )
    assert reply["type"] == reply_signature, f"Unexpected D-Bus reply signature for {method}"
    return reply["data"]


def execute(verb, name, config=b"", *, expected=0):
    reply = call(
        BUS, OBJECT, BUS, "Execute", "ssay", verb, name, str(len(config)), *map(str, config),
        reply_signature="u",
    )
    assert reply == [expected], f"{verb} {name}: {reply}"


def check_empty_inventory():
    status, capabilities, profiles, complete = call(
        BUS, OBJECT, BUS, "ListProfiles", reply_signature="uua(su)b"
    )
    assert status == 0 and complete
    assert capabilities & REQUIRED_TOOLS == REQUIRED_TOOLS
    assert profiles == []


def service_state():
    # NixOS delegates activation to systemd. Native packages use D-Bus directly.
    unit = os.environ.get("NM_SIDEBAR_AWG_UNIT")
    if unit:
        return run("systemctl", "show", "--property=ActiveState", "--value", unit)
    bus = "org.freedesktop.DBus"
    (owned,) = call(bus, "/org/freedesktop/DBus", bus, "NameHasOwner", "s", BUS, reply_signature="b")
    return "active" if owned else "inactive"


def wait_for_idle_exit():
    deadline = time.monotonic() + 60
    while service_state() != "inactive":
        if time.monotonic() >= deadline:
            pytest.fail("The AmneziaWG service did not exit within one minute")
        time.sleep(0.5)


def first_tunnel():
    link = LINKS / "first"
    assert (link / "tun_flags").exists()
    return (
        run("awg", "show", "first", "listen-port"),
        (link / "ifindex").read_text(),
        (link / "ifalias").read_text(),
        (RUNTIME / "first").read_bytes(),
    )


def check_clean(name):
    assert not (LINKS / name).exists()
    assert not (RUNTIME / name).exists()
    for suffix in ("conf", "dns"):
        assert not (RUNTIME / ".configs" / f"{name}.{suffix}").exists()


def test_on_demand_activation_and_profile_access():
    wait_for_idle_exit()
    nobody = pwd.getpwnam("nobody")
    denied = subprocess.run(
        ["dbus-send", "--system", "--print-reply", f"--dest={BUS}", OBJECT, f"{BUS}.ListProfiles"],
        user=nobody.pw_uid,
        group=nobody.pw_gid,
        extra_groups=(),
        text=True,
        capture_output=True,
        timeout=60,
    )
    assert denied.returncode != 0
    assert f"{BUS}.Error.NotAuthorized" in denied.stderr
    assert service_state() == "active"
    check_empty_inventory()


def test_userspace_tunnel_survives_idle_exit_and_failed_dns_switch():
    # Switching also disconnects runtime-only sessions. Refuse a nonempty guest.
    check_empty_inventory()
    assert not any(RUNTIME.glob("[!.]*"))
    check_clean("first")
    check_clean("second")
    assert run("systemctl", "is-active", RESOLVER) == "active"

    profile = b"[Interface]\nListenPort = 0\n"
    with ExitStack() as cleanup:
        for name, config in (("first", profile), ("second", profile + f"DNS = {DNS}\n".encode())):
            execute("import", name, config)
            cleanup.callback(execute, "delete", name)

        execute("up", "first")
        assert service_state() == "active"
        original = first_tunnel()
        wait_for_idle_exit()
        assert first_tunnel() == original

        try:
            run("systemctl", "stop", RESOLVER)
            execute("up", "second", expected=DNS_BACKEND_UNAVAILABLE)
            assert first_tunnel() == original
            check_clean("second")
        finally:
            run("systemctl", "start", RESOLVER)

        execute("up", "second")
        check_clean("first")
        assert DNS in run("resolvectl", "dns", "second").split()
        execute("down", "second")
        check_clean("first")
        check_clean("second")
    check_empty_inventory()
