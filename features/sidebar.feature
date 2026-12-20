@sidebar
Feature: Access the network sidebar
  Users can reach network controls without creating duplicate sidebars or
  changing their connections merely by showing or hiding the panel.

  Background:
    Given a supported Wayland session with layer-shell support

  @critical @CP_01
  Scenario: Show the sidebar when it is not running
    Given no sidebar instance is running
    And I have active connections with their identities and saved settings recorded
    When I launch "nm-sidebar --show"
    Then eventually exactly one sidebar instance is running in my session
    And the network controls eventually become visible
    And the previously active connections remain active with unchanged saved settings

  @critical @CP_01
  Scenario: Toggle the existing sidebar
    Given one initialized, idle sidebar instance is running and visible in this Wayland session
    And no external interaction is active
    And I have active connections with their identities and saved settings recorded
    When I invoke "nm-sidebar" without arguments
    Then the sidebar is eventually hidden
    When I invoke "nm-sidebar" without arguments again
    Then the same sidebar instance is eventually visible
    And no additional sidebar instance is running
    And the previously active connections remain active with unchanged saved settings

  @critical @CP_01
  Scenario: Hide the sidebar without disconnecting
    Given the sidebar is visible with an active connection
    When I invoke "nm-sidebar --hide"
    Then the sidebar is eventually hidden
    And the connection remains active
