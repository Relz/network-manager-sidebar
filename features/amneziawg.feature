@amneziawg
Feature: Safely manage privileged AmneziaWG tunnels
  Authorized users can import, replace, connect, and remove profiles without
  false success or unintended profile loss.

  Background:
    Given the sidebar's main network-list view is visible
    And the AmneziaWG service and required tools are available
    And no competing user operation or external interaction is in progress

  @critical @AWG_01
  Scenario: Deny access without authorization
    Given the test user is not authorized to manage AmneziaWG
    And "test-awg" is a valid inactive saved profile
    When the sidebar finishes checking authorization
    Then I cannot view "test-awg" or manage AmneziaWG tunnels from the sidebar
    And no AmneziaWG profile or tunnel is changed
    And no administrator password prompt appears throughout the interaction

  @ui @AWG_01
  Scenario: Hide the AmneziaWG section from unauthorized users
    Given the test user is not authorized to manage AmneziaWG
    When the sidebar finishes checking authorization
    Then the AmneziaWG section is hidden

  @critical @AWG_02
  Scenario: Import, connect, and disconnect a supported profile
    Given the test user is authorized to manage AmneziaWG
    And a supported local configuration file named "test-awg.conf" exists
    And no saved profile or tunnel named "test-awg" exists
    And no sidebar-managed tunnel is active
    When I import the file through the AmneziaWG section
    Then "test-awg" eventually appears as a saved profile
    And its connect action eventually becomes available
    When I connect "test-awg" in the sidebar
    Then "test-awg" eventually appears as active after its runtime state is confirmed
    And its disconnect action eventually becomes available
    When I disconnect "test-awg" in the sidebar
    Then "test-awg" eventually appears as inactive after its runtime state is confirmed
    And its sidebar-managed runtime resources have been cleaned up
    And its saved profile is retained

  @critical @AWG_02
  Scenario: Replace an inactive saved profile
    Given the test user is authorized to manage AmneziaWG
    And "test-awg" is a valid inactive saved profile with no runtime resources
    And "other-awg" is a separate saved profile
    And a supported local file named "test-awg.conf" contains changes to "test-awg"
    When I import the file through the AmneziaWG section
    Then the replacement confirmation identifies "test-awg" and explains that its saved configuration will be replaced
    When I confirm replacement
    Then the sidebar eventually reports that replacement succeeded
    And the saved configuration for "test-awg" matches the imported file
    And "test-awg" remains inactive without a duplicate saved profile
    And "other-awg" remains unchanged

  @critical @AWG_02
  Scenario: Cancel replacement without changing a saved profile
    Given the test user is authorized to manage AmneziaWG
    And "test-awg" is a valid inactive saved profile with no runtime resources
    And a supported local file named "test-awg.conf" contains changes to "test-awg"
    When I import the file through the AmneziaWG section
    And I cancel the replacement confirmation
    Then "test-awg" remains inactive and its saved configuration is unchanged throughout

  @integration @AWG_02
  Scenario: Cancel replacement without sending a replacement command
    Given the test user is authorized to manage AmneziaWG
    And "test-awg" is a valid inactive saved profile with no runtime resources
    And a supported local file named "test-awg.conf" contains changes to "test-awg"
    When I import the file through the AmneziaWG section
    And I cancel the replacement confirmation
    Then the sidebar sends no replacement command for "test-awg" to the service during the interaction

  @critical @AWG_02
  Scenario: Reject an unsupported import without changing saved profiles
    Given the test user is authorized to manage AmneziaWG
    And an existing saved profile named "existing-awg"
    And a local configuration file named "hook-awg.conf"
    And its configuration is otherwise valid and supported except for "PostUp = /usr/bin/true" under "[Interface]"
    And no saved profile or tunnel named "hook-awg" exists
    And the import action is available
    When I import the file through the AmneziaWG section
    Then the sidebar eventually explains that the configuration is unsupported or unsafe
    And no new profile or tunnel is created
    And "existing-awg" remains unchanged

  @critical @AWG_03
  Scenario: Switch between sidebar-managed tunnels
    Given the test user is authorized to manage AmneziaWG
    And "previous-awg" is an active sidebar-managed tunnel with a saved profile
    And "target-awg" is a valid inactive saved profile
    And no other sidebar-managed tunnels are active
    And the connect action for "target-awg" is available
    When I connect "target-awg" in the sidebar
    Then all sidebar-managed runtime resources of "previous-awg" are cleaned up before activation of "target-awg" begins
    And the sidebar eventually shows "target-awg" as active and "previous-awg" as inactive after their runtime states are confirmed
    And both saved profiles are retained

  @critical @AWG_03
  Scenario: Preserve the current tunnel when the target fails preflight checks
    Given the test user is authorized to manage AmneziaWG
    And "previous-awg" is an active sidebar-managed tunnel with a saved profile
    And "target-awg" requires DNS but no supported DNS backend is available
    And no other sidebar-managed tunnels are active
    And the connect action for "target-awg" is available
    When I connect "target-awg" in the sidebar
    Then the sidebar eventually explains that tunnel DNS is unavailable
    And "previous-awg" remains active with its runtime resources unchanged
    And "target-awg" remains inactive without runtime resources
    And both saved profiles are retained

  @critical @AWG_03
  Scenario: Report a failed switch without reconnecting the previous tunnel
    Given the test user is authorized to manage AmneziaWG
    And "previous-awg" is an active sidebar-managed tunnel with a saved profile
    And "target-awg" is a valid inactive saved profile
    And no other sidebar-managed tunnels are active
    And the connect action for "target-awg" is available
    When I connect "target-awg" in the sidebar
    And activation fails after "previous-awg" has been disconnected and cleaned up
    And cleanup of the failed target's runtime resources succeeds
    Then the sidebar eventually explains that activation failed
    And the sidebar eventually shows both tunnels as inactive after their runtime states are confirmed
    And "previous-awg" is not automatically reconnected
    And both saved profiles are retained

  @critical @AWG_03
  Scenario: Cancel removal of an active tunnel
    Given the test user is authorized to manage AmneziaWG
    And "test-awg" is an active sidebar-managed tunnel with a saved profile
    And the sidebar shows "test-awg" as active with removal available
    When I request removal of "test-awg"
    Then the confirmation identifies the profile and explains that its tunnel will be disconnected
    When I cancel removal
    Then "test-awg" remains active and its saved profile is unchanged throughout

  @integration @AWG_03
  Scenario: Cancel removal without sending a disconnect or removal command
    Given the test user is authorized to manage AmneziaWG
    And "test-awg" is an active sidebar-managed tunnel with a saved profile
    And the sidebar shows "test-awg" as active with removal available
    When I request removal of "test-awg"
    And I cancel removal
    Then the sidebar sends no disconnect or removal command for "test-awg" to the service during the interaction

  @critical @AWG_03
  Scenario: Confirm removal of an active managed tunnel
    Given the test user is authorized to manage AmneziaWG
    And "test-awg" is an active sidebar-managed tunnel with a saved profile
    And "other-awg" is a separate saved profile
    And the sidebar shows "test-awg" as active with removal available
    When I request removal of "test-awg" and confirm disconnection and removal
    Then its managed runtime resources are cleaned up before its saved profile is removed
    And "test-awg" eventually disappears from the saved profile list
    And "other-awg" remains unchanged

  @critical @AWG_03
  Scenario: Preserve a profile when runtime cleanup fails
    Given the test user is authorized to manage AmneziaWG
    And "test-awg" is an active sidebar-managed tunnel with a saved profile
    And the sidebar shows "test-awg" as active with removal available
    When I request removal of "test-awg" and confirm disconnection and removal
    And runtime cleanup fails
    Then the sidebar eventually explains that cleanup could not be completed or confirmed
    And the saved profile is retained unchanged
    And removal is not reported as successful
