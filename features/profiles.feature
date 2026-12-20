@profiles
Feature: Create and edit NetworkManager profiles
  Users can save or cancel everyday profile changes in the external editor
  and return to the sidebar without unintended connection changes.

  Background:
    Given the sidebar's main network-list view is visible
    And no external connection editor application is running
    And the dependencies for the selected profile kind are available
    And created or edited profiles will not connect automatically

  @critical @CP_08
  Scenario Outline: Create a profile through the external editor
    Given no profile named "New Test Profile" is saved
    When I choose to create a "<kind>" profile in the sidebar
    Then the external editor opens for that profile kind
    And the sidebar yields visibility to the editor
    When I enter valid settings, save as "New Test Profile", and exit the editor application
    Then the sidebar eventually becomes visible again
    And exactly one "<kind>" profile named "New Test Profile" is saved in NetworkManager and listed in the sidebar
    And the new profile is inactive
    And existing connections remain unchanged

    @wifi
    Examples: Wi-Fi
      | kind  |
      | Wi-Fi |

    @vpn @requires_vpn_plugin
    Examples: Plugin-based VPN
      | kind |
      | VPN  |

    @vpn @wireguard
    Examples: Native WireGuard
      | kind      |
      | WireGuard |

  @critical @CP_08
  Scenario Outline: Cancel creating a profile
    Given no profile named "New Test Profile" is saved
    When I choose to create a "<kind>" profile in the sidebar
    And I cancel without saving and exit the editor application
    Then the sidebar eventually becomes visible again
    And no new profile is saved in NetworkManager or listed in the sidebar
    And existing connections remain unchanged

    @wifi
    Examples: Wi-Fi
      | kind  |
      | Wi-Fi |

    @vpn @requires_vpn_plugin
    Examples: Plugin-based VPN
      | kind |
      | VPN  |

    @vpn @wireguard
    Examples: Native WireGuard
      | kind      |
      | WireGuard |

  @critical @CP_08
  Scenario Outline: Save changes to an existing profile
    Given "Test Profile" is an inactive saved "<kind>" profile with its UUID recorded
    When I edit "Test Profile" through the sidebar
    Then the external editor opens that saved profile
    And the sidebar yields visibility to the editor
    When I rename it to "Renamed Test Profile", save, and exit the editor application
    Then the sidebar eventually becomes visible again
    And the profile with the recorded UUID is named "Renamed Test Profile" in NetworkManager and the sidebar
    And no duplicate profile is created
    And existing connections remain unchanged

    @wifi
    Examples: Wi-Fi
      | kind  |
      | Wi-Fi |

    @vpn @requires_vpn_plugin
    Examples: Plugin-based VPN
      | kind |
      | VPN  |

    @vpn @wireguard
    Examples: Native WireGuard
      | kind      |
      | WireGuard |

  @critical @CP_08
  Scenario Outline: Cancel editing without changing a saved profile
    Given "Test Profile" is an inactive saved "<kind>" profile with its UUID and settings recorded
    When I edit "Test Profile" through the sidebar
    And I change its name but cancel without saving and exit the editor application
    Then the sidebar eventually becomes visible again
    And the saved profile retains its recorded UUID and settings
    And the sidebar still lists it as "Test Profile"
    And existing connections remain unchanged

    @wifi
    Examples: Wi-Fi
      | kind  |
      | Wi-Fi |

    @vpn @requires_vpn_plugin
    Examples: Plugin-based VPN
      | kind |
      | VPN  |

    @vpn @wireguard
    Examples: Native WireGuard
      | kind      |
      | WireGuard |

  @integration @CP_08
  Scenario Outline: Open the requested profile in nm-connection-editor
    Given "Test Profile" is an inactive saved "<kind>" profile with its UUID recorded
    When I choose to create a "<kind>" profile in the sidebar
    Then "nm-connection-editor" opens for a new "<kind>" profile
    When I cancel without saving and exit the editor application
    Then the sidebar eventually becomes visible again
    When I edit "Test Profile" through the sidebar
    Then "nm-connection-editor" opens the profile with the recorded UUID

    @wifi
    Examples: Wi-Fi
      | kind  |
      | Wi-Fi |

    @vpn @requires_vpn_plugin
    Examples: Plugin-based VPN
      | kind |
      | VPN  |

    @vpn @wireguard
    Examples: Native WireGuard
      | kind      |
      | WireGuard |
