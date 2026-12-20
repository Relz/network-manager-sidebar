from pytest_bdd import given, parsers, scenarios, then, when

from .support.networkmanager import KINDS

scenarios("profiles.feature")
NEW = "New Test Profile"
OLD = "Test Profile"
RENAMED = "Renamed Test Profile"


@given("the dependencies for the selected profile kind are available")
def dependencies(sidebar, network):
    network.adapter()
    sidebar.expect("Add Wi-Fi network", "button", enabled=True)
    sidebar.expect("Create VPN or WireGuard", "menu", enabled=True)
    assert not sidebar.find("No VPN plugins installed")


@given("created or edited profiles will not connect automatically")
def manual(network):
    assert not any(data["connection"]["autoconnect"] for data in network.saved().values())


@given('no profile named "New Test Profile" is saved')
def no_profile(network):
    assert not network.matching(NEW)


@given(parsers.parse('"Test Profile" is an inactive saved "{kind}" profile with its UUID recorded'))
@given(
    parsers.parse(
        '"Test Profile" is an inactive saved "{kind}" profile with its UUID and settings recorded'
    )
)
def saved(kind, sidebar, network):
    network.add(kind, OLD)
    assert network.original[OLD]["connection"]["uuid"]
    sidebar.expect(OLD, state="inactive")


@when(
    parsers.parse('I choose to create a "{kind}" profile in the sidebar'),
    target_fixture="selected_kind",
)
def create(sidebar, kind):
    if kind == "Wi-Fi":
        sidebar.click("Add Wi-Fi network", "button")
    else:
        sidebar.click("Create VPN or WireGuard", "menu", kind)
    return kind


@then("the external editor opens for that profile kind")
def opened(editor, selected_kind):
    info = editor.info()
    assert info["type"] == KINDS[selected_kind]
    assert "uuid" not in info and info["source"] is None
    assert not info["autoconnect"]


@then(parsers.parse('"nm-connection-editor" opens for a new "{kind}" profile'))
def opened_kind(editor, kind):
    opened(editor, kind)


@when('I enter valid settings, save as "New Test Profile", and exit the editor application')
def save(editor):
    editor.exit(True, NEW)


@then(
    parsers.parse(
        'exactly one "{kind}" profile named "New Test Profile" is saved in NetworkManager and listed in the sidebar'
    )
)
def added(kind, network, sidebar):
    (settings,) = network.matching(NEW).values()
    assert settings["connection"]["type"] == KINDS[kind]
    manual(network)
    sidebar.expect(NEW)
    assert len([c for c in sidebar.controls if c.role == "row" and c.name == NEW]) == 1


@then("the new profile is inactive")
def inactive(sidebar, network):
    assert not network.active(NEW, None)
    sidebar.expect(NEW, state="inactive")


@when("I cancel without saving and exit the editor application")
def cancel(editor, selected_kind):
    opened(editor, selected_kind)
    editor.exit()


@then("no new profile is saved in NetworkManager or listed in the sidebar")
def no_new(sidebar, network):
    assert len(network.saved()) == len(network.original)
    no_profile(network)
    sidebar.absent(NEW)


@when('I edit "Test Profile" through the sidebar')
def edit(sidebar):
    sidebar.click("Edit", "button", parent=OLD)


@then("the external editor opens that saved profile")
@then('"nm-connection-editor" opens the profile with the recorded UUID')
def opened_edit(editor, network):
    info = editor.info()
    assert info["uuid"] == network.original[OLD]["connection"]["uuid"]
    assert info["id"] == OLD


@when('I rename it to "Renamed Test Profile", save, and exit the editor application')
def rename(editor):
    editor.exit(True, RENAMED)


@then(
    'the profile with the recorded UUID is named "Renamed Test Profile" in NetworkManager and the sidebar'
)
def renamed(sidebar, network):
    (settings,) = network.matching(RENAMED).values()
    assert settings["connection"]["uuid"] == network.original[OLD]["connection"]["uuid"]
    assert not settings["connection"]["autoconnect"]
    sidebar.expect(RENAMED)
    sidebar.absent(OLD)


@then("no duplicate profile is created")
def no_duplicate(network):
    assert not network.matching(OLD)
    assert len(network.saved()) == len(network.original)


@when("I change its name but cancel without saving and exit the editor application")
def cancel_edit(editor, network):
    opened_edit(editor, network)
    editor.exit(False, RENAMED)


@then("the saved profile retains its recorded UUID and settings")
def retained(network):
    network.unchanged(OLD)
    assert not network.matching(RENAMED)


@then('the sidebar still lists it as "Test Profile"')
def original(sidebar):
    sidebar.expect(OLD, state="inactive")
