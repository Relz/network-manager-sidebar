@wired
Feature: Connect and disconnect a wired port
  A port with carrier stays visible so users can disconnect and reconnect it
  without losing its profile or interrupting independent connections.

  @critical @CP_09
  Scenario: Display an externally established wired connection
    Given NetworkManager has activated "Test Ethernet" outside the sidebar
    When I show the sidebar's main network-list view
    Then the sidebar eventually shows "Test Ethernet" as active

  @critical @CP_09
  Scenario: Reflect changes to the wired link without restarting
    Given the open sidebar shows "Test Ethernet" as active
    When I unplug its cable
    Then NetworkManager eventually reports "Test Ethernet" as inactive
    And the sidebar eventually stops showing "Test Ethernet" as active
    When I plug the cable back into the same port
    Then the sidebar eventually shows the port with the state reported by NetworkManager

  @ui @CP_09
  Scenario: Hide and restore the wired row as the cable link changes
    Given the sidebar lists "Test Ethernet" as active in the Wired section
    When I unplug its cable
    Then the port's row eventually disappears without restarting the sidebar
    When I plug the cable back into the same port
    Then its row eventually reappears in the Wired section

  @critical @CP_05
  Scenario: Create a wired profile on the first connection
    Given a disconnected, managed Ethernet port has carrier and no available profile
    And the network supports automatic IP configuration
    When I show the sidebar's main network-list view
    Then the port appears as disconnected and no profile is created
    When I connect that port in the sidebar
    Then NetworkManager eventually activates a new wired profile on that port
    And the sidebar shows the connected profile

  @critical @CP_05
  Scenario: Reconnect the original profile on the same port
    Given the sidebar shows the saved profile "Test Ethernet" as active
    And its port keeps carrier and has another compatible autoconnect profile
    And an independent connection is active
    When I disconnect "Test Ethernet" in the sidebar
    Then NetworkManager eventually reports "Test Ethernet" as inactive
    And the port stays disconnected and available to reconnect in the sidebar
    And the saved profile retains its UUID and settings
    When I reconnect that port in the sidebar
    Then NetworkManager eventually activates the same profile UUID on that port
    And the sidebar shows "Test Ethernet" as connected
    And no duplicate profile is created
    And the independent connection remains active throughout

  @integration @CP_05
  Scenario Outline: Repeated clicks submit only one request
    Given the sidebar shows a wired port ready to <action>
    And the fixture records the sidebar's connection requests for that port and delays the first reply
    When I click the row twice before the first request completes
    Then the fixture records exactly one request for that port
    And that request is to <action>

    Examples:
      | action     |
      | connect    |
      | disconnect |
