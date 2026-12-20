import pytest
from pytest_bdd import given, scenarios, then, when

scenarios("sidebar.feature")
TEST_PROFILE = "Test Ethernet"


@pytest.fixture
def connected(network):
    network.add_active_ethernet(1, TEST_PROFILE)
    network.add_active_ethernet(2, "Other Ethernet")
    assert len(network.snapshot()) == 2
    return network


@given("a supported Wayland session with layer-shell support")
def wayland_session(desktop):
    assert desktop.display.is_socket()


@given("no sidebar instance is running")
def no_sidebar(sidebar):
    sidebar.assert_stopped()


@given("one initialized, idle sidebar instance is running and visible in this Wayland session")
@given("the sidebar is visible with an active connection", target_fixture="before")
def visible_sidebar(sidebar, connected):
    sidebar.launch()
    sidebar.wait_for_instance()
    sidebar.wait_visible(TEST_PROFILE)
    return connected.snapshot()


@given("no external interaction is active")
def no_external_interaction(sidebar):
    assert not sidebar.session.name_has_owner("org.gnome.nm_connection_editor")
    assert len(sidebar.ui.windows(sidebar.app)) == 1


@given(
    "I have active connections with their identities and saved settings recorded",
    target_fixture="before",
)
def record_connections(connected):
    return connected.snapshot()


@when('I launch "nm-sidebar --show"')
def show(sidebar):
    sidebar.launch()


@when('I invoke "nm-sidebar" without arguments')
@when('I invoke "nm-sidebar" without arguments again')
def toggle(sidebar):
    sidebar.invoke()


@when('I invoke "nm-sidebar --hide"')
def hide(sidebar):
    sidebar.invoke("--hide")


@then("eventually exactly one sidebar instance is running in my session")
def one_instance(sidebar):
    sidebar.wait_for_instance()


@then("the network controls eventually become visible")
@then("the same sidebar instance is eventually visible")
def visible(sidebar):
    sidebar.wait_visible(TEST_PROFILE)


@then("the sidebar is eventually hidden")
def hidden(sidebar):
    sidebar.wait_hidden()


@then("no additional sidebar instance is running")
def same_instance(sidebar):
    sidebar.assert_single_instance()


@then("the previously active connections remain active with unchanged saved settings")
@then("the connection remains active")
def unchanged(connected, before):
    assert connected.snapshot() == before
