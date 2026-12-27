from pathlib import Path

import dbus
import pytest
from dbusmock import MOCK_IFACE, SpawnedMock
from dbusmock.templates import polkitd
from pytest_bdd import given, parsers, scenarios, then, when

from .mocks import awg_mock
from .support import AWG_DRIVER
from .support.networkmanager import key

scenarios("amneziawg.feature")
POLICY = "dev.relz.NmSidebar.manage-amneziawg"
IMPORT = "Import AmneziaWG configuration"
TEST = "test-awg"
PREVIOUS = "previous-awg"
TARGET = "target-awg"
# Public helper exit statuses from amneziawg/amneziawg.h.
INVALID_CONFIG = 6
QUICK_FAILED = 12
DNS_BACKEND_UNAVAILABLE = 27
FIREWALL_CLEANUP_FAILED = 33


def config(port=51820):
    return f"[Interface]\nPrivateKey = {key()}\nListenPort = {port}\n".encode()


class Tunnels:
    def __init__(self, helper, home, policy, service):
        self.helper = helper
        self.home = home
        self.policy = dbus.Interface(policy.obj, MOCK_IFACE)
        self.service = dbus.Interface(service.obj, MOCK_IFACE)
        self.saved = home / "etc/amnezia/amneziawg"
        self.runtime = home / "run/nm-sidebar/amneziawg"
        self.links = home / "links"
        self.before = {}
        self.ready = False

    def seed(self, name, active=False, dns=None):
        data = config()
        if dns:
            data += f"DNS = {dns}\n".encode()
        awg_mock.run(self.helper, "import", name, data).check_returncode()
        self.before[name] = data
        if active:
            awg_mock.run(self.helper, "up", name).check_returncode()
            assert (self.links / name).is_file()

    def snapshot(self):
        return {path.stem: path.read_bytes() for path in self.saved.glob("*.conf")}

    def resources(self, name):
        files = (
            self.links / name,
            self.runtime / name,
            self.runtime / ".configs" / f"{name}.conf",
            self.runtime / ".configs" / f"{name}.dns",
        )
        return [p for p in files if p.exists()]

    def refresh(self, sidebar):
        if not self.ready:
            # Notify the application after all initial profiles have been seeded.
            self.policy.EmitSignal(polkitd.MAIN_IFACE, "Changed", "", [])
            sidebar.expect(IMPORT, "button", enabled=True)
            for name in self.before:
                sidebar.expect(name, state="active" if (self.links / name).exists() else "inactive")
            self.ready = True

    def commands(self):
        return [(args[0], args[1]) for _, args in self.service.GetMethodCalls("Execute")]

    def trace(self):
        return (self.home / "trace").read_text().splitlines()

    def hold(self):
        (self.home / "hold").touch()

    def release(self, sidebar, verb, name, code=0, fault=None):
        request = self.home / "request"
        sidebar.wait(
            lambda: request.exists() and request.read_text() == f"{verb} {name}",
            f"{verb} request for {name}",
        )
        if fault:
            (self.home / fault).touch()
        (self.home / "hold").unlink()
        assert self.commands() == [(verb, name)]
        assert self.trace()[-1] == f"result {verb} {name} {code}"


@pytest.fixture(autouse=True)
def awg(build, desktop, logs):
    home = Path(desktop.env["HOME"])
    for directory in ("run", "etc", "links"):
        (home / directory).mkdir(mode=0o700)
    helper = build / AWG_DRIVER
    with (
        (logs / "polkit.log").open("w") as auth,
        (logs / "amneziawg.log").open("w") as log,
        SpawnedMock.spawn_with_template("polkitd", stdout=auth, stderr=auth) as policy,
        SpawnedMock.spawn_with_template(
            awg_mock.__file__, {"Helper": str(helper)}, stdout=log, stderr=log
        ) as service,
    ):
        try:
            yield Tunnels(helper, home, policy, service)
        finally:
            (home / "hold").unlink(missing_ok=True)


@given("the AmneziaWG service and required tools are available")
def available(awg, network):
    assert network.bus.name_has_owner(awg_mock.BUS_NAME)
    awg_mock.run(awg.helper, "list-profiles").check_returncode()


@given("no competing user operation or external interaction is in progress")
def idle(awg, sidebar):
    assert not awg.commands()
    assert not any(c.role in ("dialog", "chooser") for c in sidebar.inspect())


@given("the test user is not authorized to manage AmneziaWG")
def deny(awg):
    awg.policy.SetAllowed(dbus.Array([], signature="s"))


@given("the test user is authorized to manage AmneziaWG")
def allow(awg, sidebar):
    sidebar.message("authorization denied")
    awg.policy.SetAllowed([POLICY])


@given(parsers.parse('"{name}" is a valid inactive saved profile'))
@given(parsers.parse('"{name}" is a valid inactive saved profile with no runtime resources'))
@given(parsers.parse('"{name}" is a separate saved profile'))
@given(parsers.parse('an existing saved profile named "{name}"'))
def saved(awg, name):
    awg.seed(name)
    assert not awg.resources(name)


@given(
    parsers.parse('"{name}" is an active sidebar-managed tunnel with a saved profile'),
    target_fixture="active_resources",
)
def managed(awg, name):
    awg.seed(name, True)
    resources = awg.resources(name)
    assert len(resources) == 4
    return {path: path.read_bytes() for path in resources}


@when("the sidebar finishes checking authorization")
def checked(awg, sidebar):
    sidebar.message("authorization denied")
    calls = awg.policy.GetMethodCalls("CheckAuthorization")
    assert calls and all(args[1] == POLICY for _, args in calls)
    sidebar.expect("Networking", "switch")


@then('I cannot view "test-awg" or manage AmneziaWG tunnels from the sidebar')
@then("the AmneziaWG section is hidden")
def hidden(awg, sidebar):
    assert not awg.service.GetMethodCalls("ListProfiles")
    sidebar.absent("AmneziaWG", "label")
    sidebar.absent(IMPORT, "button")
    sidebar.absent(TEST)


@then("no AmneziaWG profile or tunnel is changed")
def denied(awg):
    assert not awg.commands()
    assert awg.snapshot() == awg.before and not awg.resources(TEST)


@then("no administrator password prompt appears throughout the interaction")
def no_prompt(awg):
    # POLKIT_CHECK_AUTHORIZATION_FLAGS_NONE rules out interactive prompts.
    assert all(args[3] == 0 for _, args in awg.policy.GetMethodCalls("CheckAuthorization"))


@given('a supported local configuration file named "test-awg.conf" exists', target_fixture="file")
@given(
    'a supported local file named "test-awg.conf" contains changes to "test-awg"',
    target_fixture="file",
)
def local(awg):
    path = awg.home / "test-awg.conf"
    path.write_bytes(config(51825))
    assert path.read_bytes() != awg.before.get(TEST)
    return path


@given('a local configuration file named "hook-awg.conf"', target_fixture="file")
def hook(awg):
    path = awg.home / "hook-awg.conf"
    path.write_bytes(config())
    return path


@given(
    'its configuration is otherwise valid and supported except for "PostUp = /usr/bin/true" under "[Interface]"'
)
def add_hook(file):
    file.write_bytes(file.read_bytes() + b"PostUp = /usr/bin/true\n")


@given(parsers.parse('no saved profile or tunnel named "{name}" exists'))
def missing(awg, name):
    assert name not in awg.snapshot() and not awg.resources(name)


@given("no sidebar-managed tunnel is active")
def empty(awg):
    assert not list(awg.links.iterdir())


@given("the import action is available")
def can_import(awg, sidebar):
    awg.refresh(sidebar)
    sidebar.expect(IMPORT, "button", enabled=True)


@when("I import the file through the AmneziaWG section")
def select(sidebar, awg, file):
    can_import(awg, sidebar)
    sidebar.click(IMPORT, "button")
    sidebar.choose("Import AmneziaWG Configuration", file)
    sidebar.wait(lambda: ("import", file.stem) in awg.commands(), "AmneziaWG import")


@then('"test-awg" eventually appears as a saved profile')
def imported(awg, sidebar, file):
    sidebar.expect(TEST, state="inactive")
    assert awg.snapshot() == {TEST: file.read_bytes()}
    awg.before[TEST] = file.read_bytes()


@then("its connect action eventually becomes available")
def connectable(sidebar):
    sidebar.expect(TEST, enabled=True, state="inactive")


@when(parsers.parse('I connect "{name}" in the sidebar'))
def connect(sidebar, awg, name):
    if name == TARGET:
        awg.hold()
    sidebar.click(name, state="inactive")
    if name == TARGET:
        sidebar.expect(name, state="connecting")
        sidebar.no_success(name)


@then('"test-awg" eventually appears as active after its runtime state is confirmed')
def connected(awg, sidebar):
    sidebar.expect(TEST, state="active")
    assert len(awg.resources(TEST)) == 4
    assert awg.commands()[-1] == ("up", TEST)


@then("its disconnect action eventually becomes available")
def disconnectable(sidebar):
    sidebar.expect(TEST, enabled=True, state="active")


@when('I disconnect "test-awg" in the sidebar')
def disconnect(sidebar):
    sidebar.click(TEST, state="active")


@then('"test-awg" eventually appears as inactive after its runtime state is confirmed')
def disconnected(awg, sidebar):
    sidebar.expect(TEST, state="inactive", enabled=True)
    assert awg.commands() == [("import", TEST), ("up", TEST), ("down", TEST)]


@then("its sidebar-managed runtime resources have been cleaned up")
def cleaned(awg):
    assert not awg.resources(TEST)


@then("its saved profile is retained")
@then("both saved profiles are retained")
@then("the saved profile is retained unchanged")
def retained(awg):
    assert awg.snapshot() == awg.before


@then(
    'the replacement confirmation identifies "test-awg" and explains that its saved configuration will be replaced'
)
def confirmation(sidebar):
    assert "configuration will be replaced" in sidebar.expect("Replace test-awg?", "dialog").detail


@when("I confirm replacement")
def replace(sidebar):
    sidebar.respond("Replace test-awg?", "Replace")


@then("the sidebar eventually reports that replacement succeeded")
def success(sidebar):
    sidebar.message("Replaced AmneziaWG tunnel test-awg")


@then('the saved configuration for "test-awg" matches the imported file')
def replaced(awg, file):
    assert awg.commands() == [("import", TEST), ("replace", TEST)]
    assert awg.snapshot()[TEST] == file.read_bytes()


@then('"test-awg" remains inactive without a duplicate saved profile')
def unique(awg, sidebar):
    assert awg.snapshot().keys() == awg.before.keys()
    cleaned(awg)
    connectable(sidebar)
    assert sum(c.role == "row" and c.name == TEST for c in sidebar.controls) == 1


@then(parsers.parse('"{name}" remains unchanged'))
def unchanged(awg, name):
    assert awg.snapshot()[name] == awg.before[name]


@when("I cancel the replacement confirmation")
def cancel_replace(sidebar):
    sidebar.respond("Replace test-awg?", "Cancel")
    connectable(sidebar)


@then('"test-awg" remains inactive and its saved configuration is unchanged throughout')
def kept(awg):
    retained(awg)
    cleaned(awg)
    no_replace(awg)


@then(
    'the sidebar sends no replacement command for "test-awg" to the service during the interaction'
)
def no_replace(awg):
    assert awg.commands() == [("import", TEST)]


@then("the sidebar eventually explains that the configuration is unsupported or unsafe")
def unsupported(sidebar):
    sidebar.message("unsafe directives")


@then("no new profile or tunnel is created")
def no_new(awg):
    assert awg.commands() == [("import", "hook-awg")]
    assert awg.trace()[-1] == f"result import hook-awg {INVALID_CONFIG}"
    retained(awg)
    missing(awg, "hook-awg")
    empty(awg)


@given("no other sidebar-managed tunnels are active")
def one_active(awg):
    assert [p.name for p in awg.links.iterdir()] == [PREVIOUS]


@given('"target-awg" requires DNS but no supported DNS backend is available')
def needs_dns(awg):
    awg.seed(TARGET, dns="192.0.2.53")
    assert not awg.resources(TARGET)


@given('the connect action for "target-awg" is available')
def target_ready(awg, sidebar):
    awg.refresh(sidebar)
    sidebar.expect(TARGET, enabled=True, state="inactive")


def cleanup_order(awg, name, next_event):
    trace = awg.trace()
    boundary = trace.index(next_event)
    for event in (
        f"down {name}",
        f"removed runtime/{name}.conf",
        f"removed runtime/{name}.dns",
        f"removed runtime/{name}",
    ):
        assert trace.index(event) < boundary
    assert not awg.resources(name)


@then(
    'all sidebar-managed runtime resources of "previous-awg" are cleaned up before activation of "target-awg" begins'
)
def switched(awg, sidebar):
    awg.release(sidebar, "up", TARGET)
    cleanup_order(awg, PREVIOUS, "up target-awg")


@then(
    'the sidebar eventually shows "target-awg" as active and "previous-awg" as inactive after their runtime states are confirmed'
)
def states(awg, sidebar):
    sidebar.expect(TARGET, state="active", enabled=True)
    sidebar.expect(PREVIOUS, state="inactive", enabled=True)
    assert len(awg.resources(TARGET)) == 4


@then("the sidebar eventually explains that tunnel DNS is unavailable")
def dns_unavailable(awg, sidebar):
    awg.release(sidebar, "up", TARGET, DNS_BACKEND_UNAVAILABLE)
    sidebar.message("Tunnel DNS requires")


@then('"previous-awg" remains active with its runtime resources unchanged')
def previous_preserved(awg, sidebar, active_resources):
    sidebar.expect(PREVIOUS, state="active", enabled=True)
    assert "down previous-awg" not in awg.trace()
    assert {path: path.read_bytes() for path in awg.resources(PREVIOUS)} == active_resources


@then('"target-awg" remains inactive without runtime resources')
def target_untouched(awg, sidebar):
    sidebar.expect(TARGET, state="inactive", enabled=True)
    sidebar.no_success(TARGET)
    assert "up target-awg" not in awg.trace()
    assert not awg.resources(TARGET)


@when('activation fails after "previous-awg" has been disconnected and cleaned up')
def fail_switch(awg, sidebar):
    awg.release(sidebar, "up", TARGET, QUICK_FAILED, "fail-up")
    cleanup_order(awg, PREVIOUS, "up target-awg")


@when("cleanup of the failed target's runtime resources succeeds")
def rollback(awg):
    cleanup_order(awg, TARGET, f"result up target-awg {QUICK_FAILED}")


@then("the sidebar eventually explains that activation failed")
def failed(sidebar):
    sidebar.message("could not change tunnel target-awg")
    sidebar.no_success(TARGET)


@then(
    "the sidebar eventually shows both tunnels as inactive after their runtime states are confirmed"
)
def inactive(sidebar):
    for name in (PREVIOUS, TARGET):
        sidebar.expect(name, enabled=True, state="inactive")


@then('"previous-awg" is not automatically reconnected')
def no_reconnect(awg):
    empty(awg)
    assert "up previous-awg" not in awg.trace()
    assert awg.commands() == [("up", TARGET)]


@given('the sidebar shows "test-awg" as active with removal available')
def removable(awg, sidebar):
    awg.refresh(sidebar)
    sidebar.expect(TEST, state="active")
    sidebar.expect("Disconnect and remove", "button", parent=TEST, enabled=True)


@when('I request removal of "test-awg"')
def request_removal(sidebar):
    sidebar.click("Disconnect and remove", "button", parent=TEST)


@then("the confirmation identifies the profile and explains that its tunnel will be disconnected")
def disclosure(sidebar):
    assert "disconnects the tunnel" in sidebar.expect("Remove test-awg?", "dialog").detail


@when("I cancel removal")
def cancel(sidebar):
    sidebar.respond("Remove test-awg?", "Cancel")
    disconnectable(sidebar)


@then('"test-awg" remains active and its saved profile is unchanged throughout')
def still_active(awg):
    assert len(awg.resources(TEST)) == 4
    retained(awg)
    no_request(awg)


@then(
    'the sidebar sends no disconnect or removal command for "test-awg" to the service during the interaction'
)
def no_request(awg):
    assert not awg.commands()


@when('I request removal of "test-awg" and confirm disconnection and removal')
def confirm(awg, sidebar):
    request_removal(sidebar)
    disclosure(sidebar)
    awg.hold()
    sidebar.respond("Remove test-awg?", "Disconnect and remove")


@then("its managed runtime resources are cleaned up before its saved profile is removed")
def remove(awg, sidebar):
    awg.release(sidebar, "delete", TEST)
    cleanup_order(awg, TEST, "removed saved/test-awg.conf")
    assert TEST not in awg.snapshot()


@then('"test-awg" eventually disappears from the saved profile list')
def gone(sidebar):
    sidebar.absent(TEST)
    sidebar.expect("other-awg")


@when("runtime cleanup fails")
def fail_cleanup(awg, sidebar):
    awg.release(sidebar, "delete", TEST, FIREWALL_CLEANUP_FAILED, "fail-cleanup")
    assert "down test-awg" in awg.trace()
    assert "removed saved/test-awg.conf" not in awg.trace()
    assert (awg.runtime / TEST).exists()


@then("the sidebar eventually explains that cleanup could not be completed or confirmed")
def explained(sidebar):
    sidebar.message("firewall cleanup could not be confirmed")


@then("removal is not reported as successful")
def not_removed(sidebar):
    sidebar.expect(TEST)
    assert not any("Removed AmneziaWG" in event for event in sidebar.history())
