import secrets

import pytest
from pytest_bdd import given, parsers, scenarios, then, when

scenarios("wifi.feature")
SSID = "Test WiFi"
PROMPT = f"Connect to {SSID}"


@pytest.fixture(autouse=True)
def adapter(network):
    # The launch must be able to request an initial scan.
    network.adapter()


@given("a compatible Wi-Fi adapter is available")
def available(network):
    assert network.wifi in network.manager("Devices")
    assert network.manager("WirelessHardwareEnabled")


@given('"Test WiFi" was previously out of range')
def out_of_range(sidebar, network):
    assert not network.aps
    sidebar.absent(SSID)


@given('no profile is saved for "Test WiFi"')
@given('no matching profile is saved for "Test WiFi"')
def no_profile(network):
    assert not network.matching(SSID)


@when('I reopen the sidebar within range of the WPA2-Personal network "Test WiFi"')
def reopen(sidebar, network):
    sidebar.invoke("--hide")
    sidebar.wait_hidden()
    network.broadcast()
    sidebar.invoke("--show")


@then('"Test WiFi" eventually becomes available for selection')
def selectable(sidebar):
    sidebar.expect(SSID, enabled=True, state="inactive")


def submit(sidebar, network, password):
    sidebar.click("Password", "password", password)
    sidebar.respond(PROMPT, "Connect")
    sidebar.wait(lambda: network.active(SSID, 1), "pending Wi-Fi activation")
    data, device, ap = network.calls("AddAndActivateConnection")[-1]
    assert device == network.wifi and ap in ("/", network.aps[SSID])
    assert bytes(data["802-11-wireless"]["ssid"]).decode() == SSID
    assert data["802-11-wireless-security"]["psk"] == password


@when('I select "Test WiFi" and submit its correct password', target_fixture="profile")
def join(sidebar, network):
    sidebar.click(SSID)
    submit(sidebar, network, network.password)
    return SSID


@then('a connection profile for "Test WiFi" is saved')
def saved(network):
    network.assert_compatible(SSID)


@given('the controlled WPA2-Personal network "Test WiFi" is broadcasting')
def broadcast_on_scan(sidebar, network):
    sidebar.wait(lambda: network.calls("RequestScan", network.wifi), "initial scan")
    (network.home / "broadcast").write_text(SSID)


@given(
    'NetworkManager has not yet observed an access point for "Test WiFi" on the managed test adapter'
)
def unobserved(network):
    assert not network.observed()


@given("no Wi-Fi scan is in progress")
def settled(sidebar):
    sidebar.expect("No networks found")


@given(
    parsers.parse(
        "at least {seconds:d} seconds have elapsed since the sidebar's last Wi-Fi scan request"
    )
)
def interval(sidebar, network, seconds):
    assert sidebar.request(f"advance-scan-clock {seconds}") == ["ok"]
    assert len(network.calls("RequestScan", network.wifi)) == 1


@when("I hide and show the sidebar again")
def rescan(sidebar, network):
    sidebar.invoke("--hide")
    sidebar.wait_hidden()
    assert len(network.calls("RequestScan", network.wifi)) == 1
    sidebar.invoke("--show")
    sidebar.expect("Networking", "switch")


@then(
    "the fixture records a new Wi-Fi scan request for the test adapter after the sidebar is shown"
)
def scan_recorded(sidebar, network):
    sidebar.wait(lambda: len(network.calls("RequestScan", network.wifi)) == 2, "second scan")


@then('NetworkManager eventually reports "Test WiFi" in the resulting scan observations')
def found(sidebar, network):
    sidebar.wait(lambda: SSID in network.observed(), "SSID in scan results")
    selectable(sidebar)


@given("the test adapter is the only managed Wi-Fi adapter eligible for that profile")
def only_adapter(network):
    assert network.manager("Devices") == [network.wifi]
    network.assert_compatible(SSID)


@given("the test adapter is disconnected")
def disconnected(network):
    assert not network.manager("ActiveConnections")


@given('the test adapter is connected to "Other Test WiFi"')
def other_active(network, sidebar):
    network.add("Wi-Fi", "Other Test WiFi", active=True)
    sidebar.expect("Other Test WiFi", state="active")


@given(
    "the saved profile is compatible with the managed test adapter and selectable in the sidebar"
)
def ready(sidebar, network):
    network.assert_compatible(SSID)
    sidebar.wait(
        lambda: (row := sidebar.find(SSID, enabled=True)) and "Saved" in row.detail,
        "selectable saved Wi-Fi profile",
    )


@when('I select the saved profile for "Test WiFi"')
def select_saved(sidebar, network):
    ready(sidebar, network)
    sidebar.click(SSID)
    sidebar.wait(lambda: network.calls("ActivateConnection"), "saved activation request")
    (path,) = network.matching(SSID)
    assert network.calls("ActivateConnection") == [[path, network.wifi, "/"]]


@then("no password prompt is shown")
def no_prompt(sidebar):
    sidebar.absent(PROMPT, "dialog")
    assert f"dialog: {PROMPT}" not in sidebar.history()
    assert not any("password needed" in event for event in sidebar.history())


@then("the existing saved profile is reused without creating a duplicate")
def reused(network):
    network.unchanged(SSID)
    assert not network.calls("AddAndActivateConnection")


@then("no other Wi-Fi network is shown as active on that adapter")
def sole_active(sidebar):
    active = [c.name for c in sidebar.inspect() if c.role == "row" and c.state == "active"]
    assert active == [SSID]


@given('the controlled WPA2-Personal network "Test WiFi" is available and inactive')
@given(
    'the controlled WPA2-Personal network "Test WiFi" is available on the same adapter as "Existing WiFi"'
)
def in_range(network, sidebar):
    network.broadcast()
    selectable(sidebar)


@given("the sidebar handles password prompts for this network")
@given("no other NetworkManager secret agent handles credential requests")
def no_agent(network):
    assert network.manager("WirelessEnabled")
    assert not network.bus.name_has_owner("org.freedesktop.secrets")
    assert SSID in network.observed()


@when('I submit an incorrect password that meets the format requirements for "Test WiFi"')
@when('I submit an incorrect passphrase of 8–63 printable ASCII characters for "Test WiFi"')
def incorrect(sidebar, network):
    sidebar.click(SSID)
    submit(sidebar, network, secrets.token_hex(8))
    sidebar.expect(SSID, state="connecting")


@when(parsers.parse('NetworkManager reports DEACTIVATED with reason "{reason}" for that attempt'))
def rejected(network, reason):
    network.complete(SSID, {"login-failed": 10, "no-secrets": 9}[reason])


@when("the network rejects the password")
def wrong_password(network):
    rejected(network, "login-failed")


@then('"Test WiFi" is not shown as active')
def not_active(sidebar):
    sidebar.absent(SSID, state="active")
    sidebar.no_success(SSID)


@then("the sidebar eventually requests corrected credentials")
@then('the sidebar eventually requests corrected credentials for "Test WiFi"')
def correction(sidebar):
    sidebar.expect(PROMPT, "dialog")
    sidebar.expect("Password", "password", enabled=True)


@when("I submit the correct password")
def correct(sidebar, network):
    submit(sidebar, network, network.password)


@given('I am connected to "Existing WiFi"')
def existing(network, sidebar):
    network.add("Wi-Fi", "Existing WiFi", active=True)
    sidebar.expect("Existing WiFi", state="active")


@when('I select "Test WiFi" and cancel its password prompt')
def cancel(sidebar):
    sidebar.click(SSID)
    sidebar.respond(PROMPT, "Cancel")


@then('the sidebar does not attempt to connect to "Test WiFi"')
def no_attempt(network):
    assert not network.calls("ActivateConnection")
    assert not network.calls("AddAndActivateConnection")


@then('"Existing WiFi" remains active throughout')
def preserved(network, sidebar):
    network.preserved("Existing WiFi")
    sidebar.expect("Existing WiFi", state="active")


@then('no profile is created for "Test WiFi"')
def no_new(network):
    no_profile(network)


@given('"Test WiFi" is active with a saved profile on the test adapter', target_fixture="profile")
def active(sidebar, network):
    network.add("Wi-Fi", SSID, active=True)
    sidebar.expect(SSID, state="active")
    return SSID


@given("an independent Ethernet connection is active")
def independent(network, sidebar):
    network.add_active_ethernet(1, "Test Ethernet")
    sidebar.expect("Test Ethernet", state="active")


@given('"Test WiFi" will not reconnect automatically')
def manual(network):
    assert not network.original[SSID]["connection"]["autoconnect"]


@when('I disconnect the active "Test WiFi" connection on the test adapter in the sidebar')
def disconnect(sidebar):
    sidebar.click(SSID, state="active")


@then("NetworkManager eventually reports that activation as inactive")
def inactive(sidebar, network):
    sidebar.wait(lambda: not network.active(SSID, None), "Wi-Fi deactivation")
    assert network.calls("DeactivateConnection") == [[network.started[SSID]]]


@then("the sidebar eventually no longer shows that activation as active on the test adapter")
def no_longer_active(sidebar):
    sidebar.expect(SSID, state="inactive")


@given("I do not have permission to activate that profile")
def denied(network):
    (network.home / "deny-connect").touch()


@when("NetworkManager denies the request")
def refused(network):
    assert network.calls("ActivateConnection")
    assert not network.active(SSID, None)


@then("the sidebar eventually explains that the connection request failed")
def failure(sidebar):
    sidebar.message("Could not connect Test WiFi")
    sidebar.no_success(SSID)


@then('"Test WiFi" remains active and its saved profile is unchanged throughout')
def unchanged(network, sidebar):
    network.preserved(SSID)
    sidebar.expect(SSID, state="active")


@then(
    'the sidebar sends no disconnect or removal request for "Test WiFi" to NetworkManager during the interaction'
)
def no_requests(network):
    (path,) = network.matching(SSID)
    assert not network.calls("DeactivateConnection")
    assert not network.calls("Disconnect", network.wifi)
    assert not network.calls("Delete", path)


@given('"Other Test WiFi" is a separate saved profile')
def separate(network):
    network.add("Wi-Fi", "Other Test WiFi")


@then("its saved profile is eventually absent from NetworkManager and the sidebar's saved profiles")
def removed(sidebar, network):
    sidebar.wait(lambda: not network.matching(SSID), "deleted Wi-Fi profile")
    # The AP remains visible as an unsaved network.
    sidebar.wait(
        lambda: (row := sidebar.find(SSID, state="inactive")) and "Saved" not in row.detail,
        "unsaved Wi-Fi network",
    )
    assert not sidebar.find("Remove", "button", parent=SSID)
