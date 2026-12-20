import pytest
from pytest_bdd import given, parsers, scenarios, then, when

from .support.networkmanager import PLUGIN, key

scenarios("vpn.feature")
VPN = "Test VPN"
BASE = "Test Ethernet"
CHOOSER = "Import VPN Configuration"
REASONS = {
    "an active base network connection": "VPN needs an active network connection",
    "the VPN plugin for the profile": "VPN plugin is not installed for this profile",
}


@pytest.fixture(autouse=True)
def plugin_inventory(request, desktop):
    if request.node.get_closest_marker("wireguard"):
        desktop.env["BDD_NO_PLUGIN"] = "1"


@given(
    parsers.parse('a valid saved "{kind}" profile named "Test Tunnel"'), target_fixture="profile"
)
def tunnel(network, kind):
    network.add(kind, "Test Tunnel")
    return "Test Tunnel"


@given('a saved plugin-based VPN profile named "Test VPN"', target_fixture="profile")
@given('"Test VPN" is an inactive plugin-based VPN profile', target_fixture="profile")
def plugin_profile(network):
    network.add("VPN", VPN)
    return VPN


@given("its required dependencies and credentials are available")
def ready(network, sidebar, profile):
    data = network.original[profile]
    if data["connection"]["type"] == "vpn":
        assert data["vpn"]["service-type"] == PLUGIN
        assert not sidebar.find("No VPN plugins installed")
    else:
        assert data["wireguard"]["private-key"]


@given('"Test Ethernet" is active')
@given(
    '"Test Ethernet" is an active base connection that does not require "Test VPN" as a secondary'
)
@given(
    '"Test Ethernet" is an independent active connection that does not require "Test Tunnel" as a secondary'
)
def base(network, sidebar):
    if BASE not in network.started:
        network.add_active_ethernet(1, BASE)
    assert not network.original[BASE]["connection"].get("secondaries")
    sidebar.expect(BASE, state="active")


@when(parsers.parse('I activate "{name}" in the sidebar'))
def activate(network, sidebar, name):
    sidebar.click(name, state="inactive")
    sidebar.wait(lambda: network.active(name, 1), "tunnel activation request")
    (path,) = network.matching(name)
    specific = network.started[BASE] if "vpn" in network.original[name] else "/"
    assert network.calls("ActivateConnection") == [[path, "/", specific]]


@given(
    parsers.parse('"Test Tunnel" is an active saved "{kind}" connection'), target_fixture="profile"
)
def connected(network, sidebar, kind):
    base(network, sidebar)
    network.add(kind, "Test Tunnel", active=True)
    sidebar.expect("Test Tunnel", state="active")
    return "Test Tunnel"


@given('"Test Tunnel" will not reconnect automatically')
@given('"Test VPN" will not reconnect automatically')
@given('"Test VPN" will not connect automatically')
def manual(network, profile):
    assert not network.original[profile]["connection"]["autoconnect"]


@when('I disconnect "Test Tunnel" in the sidebar')
def disconnect(sidebar):
    sidebar.click("Test Tunnel", state="active")


@then('NetworkManager eventually reports "Test Tunnel" as inactive')
def deactivated(sidebar, network, profile):
    sidebar.wait(lambda: not network.active(profile, None), "tunnel deactivation")
    assert network.calls("DeactivateConnection") == [[network.started[profile]]]


@then('the sidebar eventually no longer shows "Test Tunnel" as active')
@then('the sidebar eventually stops showing "Test VPN" as active without restarting')
def inactive(sidebar, profile):
    sidebar.expect(profile, state="inactive")
    sidebar.assert_single_instance()


@given(parsers.parse("its only missing prerequisite is {prerequisite}"))
def missing(network, sidebar, prerequisite):
    if prerequisite == "an active base network connection":
        assert not network.manager("ActiveConnections")
        ready(network, sidebar, VPN)
    else:
        ((path, data),) = network.matching(VPN).items()
        data["vpn"]["service-type"] = PLUGIN + ".missing"
        network.update(path, data)
        base(network, sidebar)


@when('I view "Test VPN" in the sidebar')
@when('I view the tooltip for the "Test VPN" row')
def view(sidebar):
    sidebar.expect(VPN, state="inactive")


@then("activation is unavailable")
def blocked(sidebar):
    sidebar.expect(VPN, enabled=False)


@then(parsers.parse("the sidebar identifies {prerequisite} as missing"))
@then(parsers.parse("the tooltip identifies {prerequisite} as missing"))
def tooltip(sidebar, prerequisite):
    sidebar.expect(VPN, tooltip=REASONS[prerequisite])


@then('the sidebar does not attempt to activate "Test VPN"')
def no_request(network):
    assert not network.calls("ActivateConnection")


@given(
    'a valid saved NetworkManager WireGuard profile named "Test WireGuard"',
    target_fixture="profile",
)
def native(network):
    network.add("WireGuard", "Test WireGuard")
    return "Test WireGuard"


@given("WireGuard kernel support is available")
def supported(network):
    assert network.original["Test WireGuard"]["connection"]["type"] == "wireguard"
    assert not (network.home / "deny-connect").exists()


@given("no base network connection is active")
def no_base(network):
    assert not network.manager("ActiveConnections")


@given("no NetworkManager VPN plugin is installed")
def no_plugin(sidebar):
    sidebar.expect("No VPN plugins installed")


@given("a supported local WireGuard configuration file", target_fixture="configuration")
def configuration_file(network):
    path = network.home / "wg-test.conf"
    path.write_text(f"[Interface]\nPrivateKey = {key()}\nListenPort = 51824\n")
    return path


@given("no profile for that configuration is saved")
def not_imported(network, configuration):
    assert not network.matching(configuration.stem)


@given("the imported profile will not connect automatically")
def no_auto(network):
    assert not network.manager("ActiveConnections")
    assert not network.saved()


@when("I start importing through the sidebar")
def choose(sidebar):
    sidebar.click("Import VPN configuration", "button")
    sidebar.expect(CHOOSER, "chooser")


@when("I import the configuration through the sidebar")
def import_profile(sidebar, configuration):
    choose(sidebar)
    sidebar.choose(CHOOSER, configuration)


@then("the configuration opens in the external editor")
@then('"nm-connection-editor" opens with the settings from the selected file')
def opened(editor, configuration):
    info = editor.info()
    assert info["source"] == str(configuration)
    assert info["type"] == "wireguard" and info["port"] == 51824
    assert not info["autoconnect"]


@when("I save the profile and exit the editor application")
def save(editor):
    editor.exit(True)


@then("the imported profile is eventually listed as inactive and available for activation")
def imported(configuration, sidebar, network):
    sidebar.expect(configuration.stem, state="inactive", enabled=True)
    (settings,) = network.matching(configuration.stem).values()
    assert settings["wireguard"]["listen-port"] == 51824
    assert not network.active(configuration.stem, None)


@when("I cancel before choosing a file without saving a profile")
def cancel_file(sidebar, editor):
    sidebar.choose(CHOOSER)
    assert not editor.running()


@when("I cancel after opening the file for editing without saving a profile")
def cancel_editor(sidebar, editor, configuration):
    sidebar.choose(CHOOSER, configuration)
    opened(editor, configuration)
    editor.exit()


@when("any external editor application opened by the import has exited")
def exited(editor):
    assert not editor.running()


@then("no profile for that configuration has been added")
def cancelled(sidebar, network, configuration):
    not_imported(network, configuration)
    assert len(network.saved()) == 1
    sidebar.absent(configuration.stem)


@given('"Test VPN" is active and displayed as active in the sidebar', target_fixture="profile")
@given('"Test VPN" is an active saved VPN profile', target_fixture="profile")
def active(network, sidebar):
    base(network, sidebar)
    network.add("VPN", VPN, active=True)
    sidebar.expect(VPN, state="active")
    return VPN


@when('"Test VPN" is disconnected outside the sidebar')
def external(network):
    network.mock.Finish(network.started[VPN], 2)


@when("NetworkManager accepts the request but reports a failure before the VPN becomes active")
def activation_failed(sidebar, network):
    sidebar.expect(VPN, state="connecting")
    network.complete(VPN, 8)  # NM_ACTIVE_CONNECTION_STATE_REASON_SERVICE_START_FAILED


@then("the sidebar eventually explains that activation failed")
def explained(sidebar):
    sidebar.message("failed to connect: Test VPN")


@then('the sidebar never reports "Test VPN" as active during the attempt')
def never_active(sidebar):
    sidebar.expect(VPN, state="inactive")
    sidebar.no_success(VPN)


@given(parsers.parse('"Test VPN" is a saved VPN profile that is {state}'), target_fixture="profile")
def saved(network, sidebar, state):
    if state == "active":
        return active(network, sidebar)
    plugin_profile(network)
    sidebar.expect(VPN, state="inactive")
    return VPN


@then(parsers.parse('"Test VPN" remains saved and {state}'))
def retained(network, sidebar, state):
    network.unchanged(VPN)
    if state == "active":
        network.preserved(VPN)
    else:
        assert not network.active(VPN, None)
    sidebar.expect(VPN, state=state)


@given('"Other Test VPN" is a separate saved profile')
def another(network):
    network.add("VPN", "Other Test VPN")


@then('eventually no active connection for "Test VPN"\'s UUID remains')
def gone(sidebar, network):
    uuid = network.original[VPN]["connection"]["uuid"]
    sidebar.wait(lambda: uuid not in network.active_uuids(), "removed VPN activation")
    expected = [[network.started[VPN]]] if VPN in network.started else []
    assert network.calls("DeactivateConnection") == expected


@then("its saved profile is eventually absent from NetworkManager and the sidebar")
def removed(sidebar, network):
    sidebar.wait(lambda: not network.matching(VPN), "VPN deletion")
    sidebar.absent(VPN)
    sidebar.expect("Other Test VPN")


@given("NetworkManager will reject its disconnection request")
def reject(network):
    (network.home / "deny-disconnect").touch()


@then("the sidebar eventually explains that disconnection failed")
def error(sidebar, network):
    sidebar.message("Could not disconnect Test VPN before removing it")
    assert network.calls("DeactivateConnection") == [[network.started[VPN]]]


@then("the saved profile is not removed")
def not_removed(network):
    network.unchanged(VPN)
    (path,) = network.matching(VPN)
    assert not network.calls("Delete", path)


@then("its displayed connection state eventually matches NetworkManager")
def matches(sidebar, network):
    retained(network, sidebar, "active")
