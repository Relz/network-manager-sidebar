from pytest_bdd import given, parsers, scenarios, then, when

scenarios("networking.feature")
SWITCHES = {
    "global networking": ("Networking", "NetworkingEnabled"),
    "Wi-Fi": ("Wi-Fi", "WirelessEnabled"),
}


@given("compatible Wi-Fi and wired devices are available")
def devices(network):
    network.adapter()
    network.ethernet()


@given('"Test WiFi" and "Test Ethernet" are active')
@given('"Test WiFi" and "Test Ethernet" have saved NetworkManager profiles and are active')
def active_devices(sidebar, network):
    network.add("Wi-Fi", "Test WiFi", active=True)
    network.add_active_ethernet(1, "Test Ethernet")
    for name in network.started:
        sidebar.expect(name, state="active")


@given("networking is enabled and Wi-Fi is disabled")
def wifi_off(network, sidebar):
    assert network.manager("NetworkingEnabled")
    network.set_manager("WirelessEnabled", False)
    sidebar.expect("Wi-Fi", "switch", state="disabled")


@given("Wi-Fi is not hardware blocked")
def unblocked(network):
    assert network.manager("WirelessHardwareEnabled")


@given("a managed Wi-Fi adapter is compatible with that profile and network")
def compatible(network):
    network.assert_compatible("Test WiFi")


@given("global networking is disabled but the Wi-Fi software radio is enabled")
def globally_off(network, sidebar):
    network.set_manager("NetworkingEnabled", False)
    assert network.manager("WirelessEnabled")
    sidebar.expect("Networking", "switch", state="disabled")


@given('the controlled WPA2-Personal network "Test WiFi" is broadcasting')
def broadcast(network):
    network.broadcast()


@given(
    '"Test WiFi" has a saved profile with valid credentials available to NetworkManager',
    target_fixture="profile",
)
@given(
    '"Test WiFi" has an inactive saved profile compatible with the test adapter',
    target_fixture="profile",
)
def saved(network):
    network.broadcast()
    network.add("Wi-Fi", "Test WiFi")
    compatible(network)
    return "Test WiFi"


@when(parsers.re(r"I turn (?P<control>Wi-Fi|global networking) (?P<value>on|off) in the sidebar"))
def toggle(sidebar, network, control, value):
    name, prop = SWITCHES[control]
    assert bool(network.manager(prop)) == (value == "off")
    sidebar.click(name, "switch", state="enabled" if value == "off" else "disabled")


@then(parsers.parse("NetworkManager eventually reports {control} as {state}"))
def reported(sidebar, network, control, state):
    if control == "networking":
        control = "global networking"
    prop = SWITCHES[control][1]
    sidebar.wait(lambda: bool(network.manager(prop)) == (state == "enabled"), f"{prop} {state}")


@then(
    parsers.parse(
        "the {control} switch eventually reflects the {state} state reported by NetworkManager"
    )
)
@then(parsers.parse("the sidebar eventually shows {control} as {state}"))
def reflected(sidebar, network, control, state):
    reported(sidebar, network, control, state)
    sidebar.expect(SWITCHES[control][0], "switch", state=state)


@then('"Test WiFi" is no longer shown as active')
def wifi_inactive(sidebar, network):
    assert not network.active("Test WiFi", None)
    sidebar.absent("Test WiFi", state="active")


@then("global networking remains enabled")
def still_enabled(network):
    assert network.manager("NetworkingEnabled")
    assert not network.calls("Enable")


@then(
    'the saved profile for "Test WiFi" eventually becomes available for activation in the sidebar'
)
def selectable(sidebar):
    row = sidebar.expect("Test WiFi", enabled=True, state="inactive")
    assert "Saved" in row.detail


@then("neither connection is shown as active")
def neither(sidebar, network):
    wifi_inactive(sidebar, network)
    assert not network.active("Test Ethernet", None)
    sidebar.absent("Test Ethernet", state="active")


@then("their saved profiles are retained")
def retained(network):
    for name in network.started:
        network.unchanged(name)


@given("NetworkManager reports the Wi-Fi hardware as disabled")
@when("Wi-Fi is blocked by hardware")
def block(network):
    network.set_manager("WirelessHardwareEnabled", False)


@given("the sidebar is displayed in English")
def english(sidebar):
    assert sidebar.env["LC_ALL"] == "C.UTF-8"
    sidebar.expect("Network", "label")


@when("I view the Wi-Fi controls in the sidebar")
def wifi_controls(sidebar):
    sidebar.expect("Wi-Fi", "label")


@then("the sidebar eventually explains that Wi-Fi is blocked by hardware")
@then('the sidebar eventually shows "Wi-Fi hardware is disabled"')
def explanation(sidebar):
    sidebar.expect("Wi-Fi hardware is disabled")


@then("the Wi-Fi enable switch is absent")
def no_switch(sidebar):
    sidebar.absent("Wi-Fi", "switch")


@then("no available Wi-Fi network can be activated")
def no_activation(sidebar, network):
    assert network.aps
    sidebar.absent("Available networks", "label")
    for name in network.aps:
        assert not sidebar.find(name, enabled=True)


@then('the saved profile for "Test WiFi" cannot be activated')
def unavailable(sidebar):
    sidebar.expect("Test WiFi", enabled=False, tooltip="Wi-Fi hardware is disabled")
