@wifi
Feature: Manage essential Wi-Fi connections
  Users can join a secured network, reuse saved credentials, and recover from
  authentication problems without false success or unintended changes.

  Background:
    Given the sidebar's main network-list view is visible
    And networking and Wi-Fi are enabled
    And a compatible Wi-Fi adapter is available

  @critical @CP_02
  Scenario: Discover and connect to a new secured network
    Given "Test WiFi" was previously out of range
    And no profile is saved for "Test WiFi"
    When I reopen the sidebar within range of the WPA2-Personal network "Test WiFi"
    Then "Test WiFi" eventually becomes available for selection
    When I select "Test WiFi" and submit its correct password
    Then the sidebar shows connection progress without reporting success while activation is pending
    And "Test WiFi" eventually appears as active after NetworkManager confirms activation
    And a connection profile for "Test WiFi" is saved

  @integration @CP_02
  Scenario: Request a fresh Wi-Fi scan when reopening after the scan interval
    Given the controlled WPA2-Personal network "Test WiFi" is broadcasting
    And NetworkManager has not yet observed an access point for "Test WiFi" on the managed test adapter
    And no Wi-Fi scan is in progress
    And at least 15 seconds have elapsed since the sidebar's last Wi-Fi scan request
    When I hide and show the sidebar again
    Then the fixture records a new Wi-Fi scan request for the test adapter after the sidebar is shown
    And NetworkManager eventually reports "Test WiFi" in the resulting scan observations

  @critical @CP_03
  Scenario Outline: Activate an available saved Wi-Fi profile
    Given "Test WiFi" is in range and NetworkManager has a saved profile with valid credentials
    And the test adapter is the only managed Wi-Fi adapter eligible for that profile
    And the profile is inactive and will not connect automatically
    And the test adapter is <initial state>
    When I select the saved profile for "Test WiFi"
    Then "Test WiFi" eventually appears as active after NetworkManager confirms activation
    And no password prompt is shown
    And the existing saved profile is reused without creating a duplicate
    And no other Wi-Fi network is shown as active on that adapter

    Examples:
      | initial state                  |
      | disconnected                   |
      | connected to "Other Test WiFi" |

  @critical @CP_04
  Scenario: Correct an incorrect Wi-Fi password
    Given the controlled WPA2-Personal network "Test WiFi" is available and inactive
    And no matching profile is saved for "Test WiFi"
    And the sidebar handles password prompts for this network
    When I submit an incorrect password that meets the format requirements for "Test WiFi"
    And the network rejects the password
    Then "Test WiFi" is not shown as active
    And the sidebar eventually requests corrected credentials
    When I submit the correct password
    Then "Test WiFi" eventually appears as active after NetworkManager confirms activation

  @integration @CP_04
  Scenario Outline: Recognize NetworkManager authentication failures
    Given the controlled WPA2-Personal network "Test WiFi" is available and inactive
    And no matching profile is saved for "Test WiFi"
    And no other NetworkManager secret agent handles credential requests
    When I submit an incorrect passphrase of 8–63 printable ASCII characters for "Test WiFi"
    And NetworkManager reports DEACTIVATED with reason "<reason>" for that attempt
    Then the sidebar eventually requests corrected credentials for "Test WiFi"

    Examples:
      | reason       |
      | login-failed |
      | no-secrets   |

  @critical @CP_04
  Scenario: Cancel the Wi-Fi password prompt
    Given I am connected to "Existing WiFi"
    And the controlled WPA2-Personal network "Test WiFi" is available on the same adapter as "Existing WiFi"
    And no matching profile is saved for "Test WiFi"
    When I select "Test WiFi" and cancel its password prompt
    Then the sidebar does not attempt to connect to "Test WiFi"
    And "Existing WiFi" remains active throughout
    And no profile is created for "Test WiFi"

  @critical @CP_05
  Scenario: Disconnect Wi-Fi without forgetting it
    Given "Test WiFi" is active with a saved profile on the test adapter
    And an independent Ethernet connection is active
    And "Test WiFi" will not reconnect automatically
    When I disconnect the active "Test WiFi" connection on the test adapter in the sidebar
    Then NetworkManager eventually reports that activation as inactive
    And the sidebar eventually no longer shows that activation as active on the test adapter
    And its saved profile is retained
    And the independent Ethernet connection remains active

  @critical @CP_09
  Scenario: Report a rejected connection request truthfully
    Given "Test WiFi" is available with a saved profile
    And the saved profile is compatible with the managed test adapter and selectable in the sidebar
    And the profile is inactive and will not connect automatically
    And I do not have permission to activate that profile
    When I select the saved profile for "Test WiFi"
    And NetworkManager denies the request
    Then the sidebar eventually explains that the connection request failed
    And the sidebar eventually shows "Test WiFi" as neither active nor connecting
    And its saved profile is retained

  @critical @CP_10
  Scenario: Cancel removal of a saved Wi-Fi profile
    Given "Test WiFi" is active with a saved profile on the test adapter
    When I request removal of "Test WiFi"
    Then the confirmation identifies "Test WiFi" and explains that it will be disconnected and its saved profile removed
    When I cancel the confirmation
    Then "Test WiFi" remains active and its saved profile is unchanged throughout

  @integration @CP_10
  Scenario: Cancel Wi-Fi removal without sending a disconnect or removal request
    Given "Test WiFi" is active with a saved profile on the test adapter
    When I request removal of "Test WiFi"
    And I cancel the confirmation
    Then the sidebar sends no disconnect or removal request for "Test WiFi" to NetworkManager during the interaction

  @critical @CP_10
  Scenario: Remove only the intended Wi-Fi profile
    Given "Test WiFi" is active with a saved profile on the test adapter
    And "Other Test WiFi" is a separate saved profile
    And an independent Ethernet connection is active
    And "Test WiFi" will not reconnect automatically
    When I request removal of "Test WiFi" and confirm disconnection and removal
    Then NetworkManager eventually reports that activation as inactive
    And its saved profile is eventually absent from NetworkManager and the sidebar's saved profiles
    And "Other Test WiFi" remains unchanged
    And the independent Ethernet connection remains active
