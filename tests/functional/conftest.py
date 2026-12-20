"""Desktop dependencies are loaded only for executable scenarios."""

import hashlib
import os
import re
import subprocess
from contextlib import closing, suppress
from pathlib import Path

import pytest
from pytest_bdd import given, parsers, then, when

from .support import AWG_DRIVER, GTK_DRIVER
from .support.cases import ScenarioCoverage


def pytest_addoption(parser):
    parser.addoption(
        "--require-all-scenarios",
        action="store_true",
        help="Fail if any Gherkin scenario or example is missing, skipped or runs twice",
    )


def pytest_sessionstart(session):
    # Resolve the feature directory after pytest-bdd has loaded pytest.ini.
    config = session.config
    if config.getoption("--require-all-scenarios"):
        config.pluginmanager.register(ScenarioCoverage())


@pytest.fixture(scope="session")
def build(pytestconfig):
    path = Path(os.environ.get("NM_SIDEBAR_BUILD_DIR", pytestconfig.rootpath / "build")).resolve()
    for name in ("nm-sidebar", "nm-sidebar-gui", GTK_DRIVER, AWG_DRIVER):
        if not (path / name).is_file() or not os.access(path / name, os.X_OK):
            pytest.fail(f"Missing executable {path / name}; see tests/functional/RUNNING.md")
    return path


@pytest.fixture
def logs(build, request):
    # Example values can contain path separators and characters rejected by
    # upload-artifact. Keep the full node ID in the digest to distinguish cases.
    name = re.sub(r"[^a-zA-Z0-9_-]+", "_", request.node.name)[:120].rstrip("_")
    digest = hashlib.sha256(request.node.nodeid.encode()).hexdigest()[:12]
    path = build / "bdd-results" / f"{name}-{digest}"
    path.mkdir(parents=True, exist_ok=True)
    (path / "failure.png").unlink(missing_ok=True)
    return path


@pytest.fixture
def desktop(logs):
    from .support.desktop import private_desktop

    with private_desktop(logs) as desktop:
        yield desktop


@pytest.fixture
def network(desktop, logs):
    import dbus
    from dbusmock import SpawnedMock
    from dbusmock.templates import networkmanager as nm

    from .support.desktop import owner_pid
    from .support.networkmanager import NetworkManager

    assert os.environ["DBUS_SYSTEM_BUS_ADDRESS"] == desktop.system.address
    with (
        closing(dbus.bus.BusConnection(desktop.system.address)) as bus,
        (logs / "networkmanager.log").open("w") as log,
        SpawnedMock.spawn_with_template(
            "networkmanager", {"Version": "1.54.0"}, stdout=log, stderr=log
        ) as server,
    ):
        assert owner_pid(bus, nm.BUS_NAME) == server.process.pid
        yield NetworkManager(bus, server)


@pytest.fixture
def sidebar(build, desktop, network, logs):
    import dbus

    from .support.sidebar import Sidebar

    assert desktop.env["DBUS_SYSTEM_BUS_ADDRESS"] == desktop.system.address
    assert desktop.env["DBUS_SESSION_BUS_ADDRESS"] == desktop.session.address
    with (
        closing(dbus.bus.BusConnection(desktop.session.address)) as bus,
        (logs / "sidebar.log").open("w") as log,
        closing(Sidebar(build, desktop.env, bus, log)) as app,
    ):
        yield app


def pytest_bdd_step_error(request):
    if "desktop" in request.fixturenames:
        # Capture only the private display, before the fixtures tear it down.
        path = request.getfixturevalue("logs") / "failure.png"
        desktop = request.getfixturevalue("desktop")
        with suppress(OSError, subprocess.TimeoutExpired):
            subprocess.run(["grim", path], env=desktop.env, timeout=3, check=False)


@given("the sidebar's main network-list view is visible")
def main_view(sidebar):
    sidebar.open()


@given("global networking is enabled")
@given("networking is enabled")
def networking_enabled(network, sidebar):
    assert network.manager("NetworkingEnabled")
    sidebar.expect("Networking", "switch", state="enabled")


@given("networking and Wi-Fi are enabled")
@given("networking and the Wi-Fi software radio are enabled")
def radios_enabled(network, sidebar):
    networking_enabled(network, sidebar)
    assert network.manager("WirelessEnabled")
    sidebar.expect("Wi-Fi", "switch", state="enabled")


@given('"Test WiFi" is available with a saved profile', target_fixture="profile")
@given(
    '"Test WiFi" is in range and NetworkManager has a saved profile with valid credentials',
    target_fixture="profile",
)
def saved_wifi(network):
    network.broadcast()
    network.add("Wi-Fi", "Test WiFi")
    return "Test WiFi"


@given("the profile is inactive and will not connect automatically")
@given("the profile will not connect automatically")
def inactive_profile(network, profile):
    assert not network.active(profile, None)
    assert not network.original[profile]["connection"]["autoconnect"]


@then('"Test Ethernet" remains active')
@then("the independent Ethernet connection remains active")
def independent_ethernet(sidebar, network):
    network.preserved("Test Ethernet")
    sidebar.expect("Test Ethernet", state="active")


@then("the sidebar shows connection progress without reporting success while activation is pending")
def pending(sidebar, network, profile):
    sidebar.expect(profile, state="connecting")
    assert network.active(profile, 1)
    sidebar.no_success(profile)


@then(
    parsers.parse('"{name}" eventually appears as active after NetworkManager confirms activation')
)
def confirm_activation(sidebar, network, name):
    pending(sidebar, network, name)
    network.complete(name)
    assert network.active(name)
    sidebar.expect(name, state="active")


@then("its saved profile is retained")
def saved_profile(network, profile):
    network.unchanged(profile)


@when(parsers.re(r'I request removal of "(?P<name>Test WiFi|Test VPN)"'))
def request_removal(sidebar, name):
    sidebar.click("Remove", "button", parent=name)
    sidebar.expect(f"Remove {name}?", "dialog")


@then(
    'the confirmation identifies "Test WiFi" and explains that it will be disconnected and its saved profile removed'
)
@then('the confirmation identifies "Test VPN" and explains the consequences for its current state')
def check_confirmation(network, sidebar, profile):
    dialog = sidebar.expect(f"Remove {profile}?", "dialog")
    assert "removes the saved" in dialog.detail and "profile" in dialog.detail
    assert ("disconnects" in dialog.detail) == bool(network.active(profile))


@when('I request removal of "Test WiFi" and confirm disconnection and removal')
@when('I request removal of "Test VPN" and confirm the disclosed consequences')
def remove(network, sidebar, profile):
    request_removal(sidebar, profile)
    check_confirmation(network, sidebar, profile)
    sidebar.respond(f"Remove {profile}?", "Remove")


@when("I cancel the confirmation")
def cancel_confirmation(sidebar, profile):
    sidebar.respond(f"Remove {profile}?", "Cancel")


@then(parsers.parse('the sidebar eventually shows "{name}" as neither active nor connecting'))
def idle(sidebar, name):
    sidebar.expect(name, state="inactive")


@then('"Other Test WiFi" remains unchanged')
@then('"Other Test VPN" remains unchanged')
def other_profile(network, profile):
    network.unchanged(f"Other {profile}")


@pytest.fixture
def editor(sidebar):
    from .support.editor import Editor

    instance = Editor(sidebar)
    try:
        yield instance
    finally:
        if instance.running() and instance.opened.exists():
            instance.exit()


@given("no external connection editor application is running")
def no_editor(editor, network, sidebar):
    assert not editor.running()
    # Keep a real activation identity to check across every editor handoff.
    network.add_active_ethernet(1, "Test Ethernet")
    sidebar.expect("Test Ethernet", state="active")


@then("the sidebar yields visibility to the editor")
def yields(sidebar, editor):
    assert editor.running()
    sidebar.wait_hidden()


@then("the sidebar eventually becomes visible again")
def restored(sidebar, editor):
    assert not editor.running()
    sidebar.wait_visible("Test Ethernet")


@then("existing connections remain unchanged")
def existing(network, sidebar):
    independent_ethernet(sidebar, network)
