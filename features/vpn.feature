@vpn
Feature: Manage VPN and NetworkManager WireGuard profiles
  Users can activate supported tunnels, import profiles, and remove them
  deliberately without false protection claims or unintended profile loss.

  Background:
    Given the sidebar's main network-list view is visible
    And global networking is enabled

  @critical @CP_07
  Scenario Outline: Activate a saved tunnel
    Given a valid saved "<kind>" profile named "Test Tunnel"
    And the profile is inactive and will not connect automatically
    And its required dependencies and credentials are available
    And "Test Ethernet" is active
    When I activate "Test Tunnel" in the sidebar
    Then the sidebar shows connection progress without reporting success while activation is pending
    And "Test Tunnel" eventually appears as active after NetworkManager confirms activation
    And "Test Ethernet" remains active

    @requires_vpn_plugin
    Examples: Plugin-based VPN
      | kind |
      | VPN  |

    @wireguard
    Examples: Native WireGuard
      | kind      |
      | WireGuard |

  @critical @CP_07
  Scenario Outline: Disconnect a tunnel without disconnecting Ethernet
    Given "Test Tunnel" is an active saved "<kind>" connection
    And "Test Ethernet" is an independent active connection that does not require "Test Tunnel" as a secondary
    And "Test Tunnel" will not reconnect automatically
    When I disconnect "Test Tunnel" in the sidebar
    Then NetworkManager eventually reports "Test Tunnel" as inactive
    And the sidebar eventually no longer shows "Test Tunnel" as active
    And its saved profile is retained
    And "Test Ethernet" remains active

    @requires_vpn_plugin
    Examples: Plugin-based VPN
      | kind |
      | VPN  |

    @wireguard
    Examples: Native WireGuard
      | kind      |
      | WireGuard |

  @critical @CP_07
  Scenario Outline: Explain an unmet VPN prerequisite
    Given a saved plugin-based VPN profile named "Test VPN"
    And the profile is inactive and will not connect automatically
    And its only missing prerequisite is <prerequisite>
    When I view "Test VPN" in the sidebar
    Then activation is unavailable
    And the sidebar identifies <prerequisite> as missing
    And the sidebar does not attempt to activate "Test VPN"

    @requires_vpn_plugin
    Examples: Missing base connection
      | prerequisite                      |
      | an active base network connection |

    Examples: Missing plugin
      | prerequisite                   |
      | the VPN plugin for the profile |

  @ui @CP_07
  Scenario Outline: Identify the missing prerequisite in the VPN tooltip
    Given "Test VPN" is an inactive plugin-based VPN profile
    And its only missing prerequisite is <prerequisite>
    When I view the tooltip for the "Test VPN" row
    Then the tooltip identifies <prerequisite> as missing

    @requires_vpn_plugin
    Examples: Missing base connection
      | prerequisite                      |
      | an active base network connection |

    Examples: Missing plugin
      | prerequisite                   |
      | the VPN plugin for the profile |

  @critical @CP_07 @wireguard
  Scenario: Activate native WireGuard without a VPN plugin or base connection
    Given a valid saved NetworkManager WireGuard profile named "Test WireGuard"
    And the profile is inactive and will not connect automatically
    And WireGuard kernel support is available
    And no base network connection is active
    And no NetworkManager VPN plugin is installed
    When I activate "Test WireGuard" in the sidebar
    Then "Test WireGuard" eventually appears as active after NetworkManager confirms activation

  @critical @CP_08 @wireguard
  Scenario: Save an imported profile through the external editor
    Given a supported local WireGuard configuration file
    And no profile for that configuration is saved
    And the imported profile will not connect automatically
    And no external connection editor application is running
    When I import the configuration through the sidebar
    Then the configuration opens in the external editor
    And the sidebar yields visibility to the editor
    When I save the profile and exit the editor application
    Then the sidebar eventually becomes visible again
    And the imported profile is eventually listed as inactive and available for activation

  @integration @CP_08 @wireguard
  Scenario: Pass the selected WireGuard configuration to nm-connection-editor
    Given a supported local WireGuard configuration file
    And no external connection editor application is running
    When I import the configuration through the sidebar
    Then "nm-connection-editor" opens with the settings from the selected file

  @critical @CP_08 @wireguard
  Scenario Outline: Cancel importing without adding a profile
    Given a supported local WireGuard configuration file
    And no profile for that configuration is saved
    And no external connection editor application is running
    When I start importing through the sidebar
    And I cancel <stage> without saving a profile
    And any external editor application opened by the import has exited
    Then the sidebar eventually becomes visible again
    And no profile for that configuration has been added
    And existing connections remain unchanged

    Examples:
      | stage                               |
      | before choosing a file              |
      | after opening the file for editing  |

  @critical @CP_09 @requires_vpn_plugin
  Scenario: Reflect a VPN disconnected outside the sidebar
    Given "Test VPN" is active and displayed as active in the sidebar
    And "Test VPN" will not reconnect automatically
    When "Test VPN" is disconnected outside the sidebar
    Then the sidebar eventually stops showing "Test VPN" as active without restarting

  @critical @CP_09 @requires_vpn_plugin
  Scenario: Report a tunnel activation failure after the request was accepted
    Given a saved plugin-based VPN profile named "Test VPN"
    And the profile is inactive and will not connect automatically
    And its required dependencies and credentials are available
    And "Test Ethernet" is an active base connection that does not require "Test VPN" as a secondary
    When I activate "Test VPN" in the sidebar
    And NetworkManager accepts the request but reports a failure before the VPN becomes active
    Then the sidebar eventually explains that activation failed
    And the sidebar never reports "Test VPN" as active during the attempt
    And the sidebar eventually shows "Test VPN" as neither active nor connecting
    And "Test Ethernet" remains active

  @critical @CP_10 @requires_vpn_plugin
  Scenario Outline: Cancel profile removal
    Given "Test VPN" is a saved VPN profile that is <state>
    And "Test VPN" will not connect automatically
    When I request removal of "Test VPN"
    Then the confirmation identifies "Test VPN" and explains the consequences for its current state
    When I cancel the confirmation
    Then "Test VPN" remains saved and <state>

    Examples:
      | state    |
      | inactive |
      | active   |

  @critical @CP_10 @requires_vpn_plugin
  Scenario Outline: Confirm removal of only the intended profile
    Given "Test VPN" is a saved VPN profile that is <state>
    And "Other Test VPN" is a separate saved profile
    And "Test Ethernet" is an active base connection that does not require "Test VPN" as a secondary
    And "Test VPN" will not connect automatically
    When I request removal of "Test VPN" and confirm the disclosed consequences
    Then eventually no active connection for "Test VPN"'s UUID remains
    And its saved profile is eventually absent from NetworkManager and the sidebar
    And "Other Test VPN" remains unchanged
    And "Test Ethernet" remains active

    Examples:
      | state    |
      | inactive |
      | active   |

  @critical @CP_10 @requires_vpn_plugin
  Scenario: Retain an active profile when disconnection before removal fails
    Given "Test VPN" is an active saved VPN profile
    And NetworkManager will reject its disconnection request
    When I request removal of "Test VPN" and confirm the disclosed consequences
    Then the sidebar eventually explains that disconnection failed
    And the saved profile is not removed
    And its displayed connection state eventually matches NetworkManager
