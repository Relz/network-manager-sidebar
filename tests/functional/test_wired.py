from pytest_bdd import given, parsers, scenarios, then, when

scenarios("wired.feature")
PROFILE = "Test Ethernet"


@given('NetworkManager has activated "Test Ethernet" outside the sidebar')
def external(network):
    network.add_active_ethernet(1, PROFILE)


@when("I show the sidebar's main network-list view")
def open_sidebar(sidebar):
    sidebar.open()


@given('the open sidebar shows "Test Ethernet" as active')
@given('the sidebar lists "Test Ethernet" as active in the Wired section')
@given('the sidebar shows the saved profile "Test Ethernet" as active')
def connected(sidebar, network):
    external(network)
    sidebar.open()
    active(sidebar)


@then('the sidebar eventually shows "Test Ethernet" as active')
@then('the sidebar shows "Test Ethernet" as connected')
def active(sidebar):
    sidebar.expect(PROFILE, parent="Wired", state="active", detail="eth1")


@when("I unplug its cable")
def unplug(network):
    network.carrier(False)


@then('NetworkManager eventually reports "Test Ethernet" as inactive')
def inactive(sidebar, network):
    sidebar.wait(lambda: not network.active(PROFILE, None), "Ethernet deactivation")


@then('the sidebar eventually stops showing "Test Ethernet" as active')
def not_active(sidebar):
    sidebar.absent(PROFILE, state="active")


@then("the port's row eventually disappears without restarting the sidebar")
def gone(sidebar):
    sidebar.wait(
        lambda: not any(c.role == "row" and c.detail == "eth1" for c in sidebar.inspect()),
        "wired row removal",
    )
    sidebar.expect("Networking", "switch")
    sidebar.assert_single_instance()


@when("I plug the cable back into the same port")
def plug(network):
    network.carrier(True)


@then("the sidebar eventually shows the port with the state reported by NetworkManager")
@then("its row eventually reappears in the Wired section")
@then("the port stays disconnected and available to reconnect in the sidebar")
def disconnected(sidebar, network):
    assert not network.active(PROFILE, None)
    sidebar.expect(PROFILE, state="disconnected", parent="Wired", enabled=True, detail="eth1")
    sidebar.assert_single_instance()


@given("a disconnected, managed Ethernet port has carrier and no available profile")
def empty(network):
    network.ethernet()
    assert not network.saved()


@given("the network supports automatic IP configuration")
def automatic(network):
    assert network.manager("NetworkingEnabled")
    assert not (network.home / "deny-connect").exists()


@then("the port appears as disconnected and no profile is created")
def no_profile(sidebar, network):
    sidebar.expect("Ethernet", state="disconnected", detail="eth1", enabled=True)
    assert not network.saved()


@when("I connect that port in the sidebar")
def connect(sidebar):
    sidebar.click("Ethernet")


@then("NetworkManager eventually activates a new wired profile on that port")
def created(sidebar, network):
    sidebar.wait(lambda: network.active("Wired eth1"), "new wired profile activation")
    (settings,) = network.saved().values()
    assert settings["connection"]["type"] == "802-3-ethernet"
    assert settings["connection"]["interface-name"] == "eth1"
    assert settings["ipv4"]["method"] == "auto"
    assert network.calls("AddAndActivateConnection")[0][1] == network.ports[1]


@then("the sidebar shows the connected profile")
def new_row(sidebar):
    sidebar.expect("Wired eth1", state="active", detail="eth1")


@given("its port keeps carrier and has another compatible autoconnect profile")
def competing(network):
    network.add("Ethernet", "Alternative", auto=True)


@given("an independent connection is active")
def independent(network):
    network.add_active_ethernet(2, "Other Ethernet")


@when('I disconnect "Test Ethernet" in the sidebar')
def disconnect(sidebar):
    sidebar.click(PROFILE, state="active")


@then("the saved profile retains its UUID and settings")
def retained(network):
    # Only a device disconnect suppresses autoconnect of the other profile.
    assert network.calls("Disconnect", network.ports[1]) == [[]]
    assert not network.active("Alternative", None)
    network.unchanged(PROFILE)


@when("I reconnect that port in the sidebar")
def reconnect(sidebar):
    sidebar.click(PROFILE, state="disconnected")


@then("NetworkManager eventually activates the same profile UUID on that port")
def same(sidebar, network):
    path = sidebar.wait(lambda: network.active(PROFILE), "original activation")
    assert path != network.started[PROFILE]
    saved, devices, data = network.snapshot()[path]
    assert data == network.original[PROFILE]
    assert devices == [network.ports[1]]
    assert network.calls("ActivateConnection") == [[saved, network.ports[1], "/"]]


@then("no duplicate profile is created")
def no_duplicate(network):
    assert len(network.saved()) == len(network.original)
    for name in network.original:
        network.unchanged(name)


@then("the independent connection remains active throughout")
def preserved(network):
    network.preserved("Other Ethernet")


@given(parsers.parse("the sidebar shows a wired port ready to {action}"))
def ready(sidebar, network, action):
    network.add("Ethernet", PROFILE, active=action == "disconnect")
    sidebar.open()
    sidebar.expect(PROFILE, tooltip=action.capitalize(), enabled=True)


@given(
    "the fixture records the sidebar's connection requests for that port and delays the first reply"
)
def delay(network):
    (network.home / "delay").touch()


@when("I click the row twice before the first request completes")
def twice(sidebar, network):
    try:
        sidebar.click(PROFILE)
        sidebar.wait((network.home / "waiting").exists, "delayed NetworkManager reply")
        row = sidebar.expect(PROFILE)
        # Send the second activation even if GTK has disabled the row.
        assert sidebar.request(str(row.index)) == ["ok"]
    finally:
        (network.home / "delay").unlink(missing_ok=True)


@then("the fixture records exactly one request for that port")
def once(network, sidebar):
    sidebar.expect(PROFILE, state="disconnected" if network.started else "active")
    requests = network.calls("ActivateConnection") + network.calls("AddAndActivateConnection")
    requests += network.calls("DeactivateConnection")
    assert len(requests) + len(network.calls("Disconnect", network.ports[1])) == 1


@then(parsers.parse("that request is to {action}"))
def request_type(action, network):
    if action == "connect":
        assert network.calls("ActivateConnection")[0][1] == network.ports[1]
    else:
        assert network.calls("Disconnect", network.ports[1]) == [[]]
