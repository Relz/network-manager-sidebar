@networking
Feature: Control Wi-Fi and global networking
  Users can deliberately disable networking at the intended scope and see
  the actual system state.

  Background:
    Given the sidebar's main network-list view is visible
    And compatible Wi-Fi and wired devices are available

  @critical @CP_06 @wifi @wired
  Scenario: Disable Wi-Fi without disabling wired networking
    Given networking and Wi-Fi are enabled
    And "Test WiFi" and "Test Ethernet" are active
    When I turn Wi-Fi off in the sidebar
    Then NetworkManager eventually reports Wi-Fi as disabled
    And the sidebar eventually shows Wi-Fi as disabled
    And "Test WiFi" is no longer shown as active
    And "Test Ethernet" remains active
    And global networking remains enabled

  @critical @CP_06 @wifi
  Scenario: Re-enable Wi-Fi
    Given networking is enabled and Wi-Fi is disabled
    And Wi-Fi is not hardware blocked
    And "Test WiFi" is available with a saved profile
    And a managed Wi-Fi adapter is compatible with that profile and network
    And the profile is inactive and will not connect automatically
    When I turn Wi-Fi on in the sidebar
    Then NetworkManager eventually reports Wi-Fi as enabled
    And the sidebar eventually shows Wi-Fi as enabled
    And the saved profile for "Test WiFi" eventually becomes available for activation in the sidebar

  @critical @CP_06 @wifi @wired
  Scenario: Disable global networking
    Given networking and Wi-Fi are enabled
    And "Test WiFi" and "Test Ethernet" have saved NetworkManager profiles and are active
    When I turn global networking off in the sidebar
    Then NetworkManager eventually reports networking as disabled
    And the sidebar eventually shows global networking as disabled
    And neither connection is shown as active
    And their saved profiles are retained

  @critical @CP_06 @wifi
  Scenario: Re-enable global networking
    Given global networking is disabled but the Wi-Fi software radio is enabled
    And Wi-Fi is not hardware blocked
    And the controlled WPA2-Personal network "Test WiFi" is broadcasting
    And "Test WiFi" has a saved profile with valid credentials available to NetworkManager
    And a managed Wi-Fi adapter is compatible with that profile and network
    And the profile is inactive and will not connect automatically
    When I turn global networking on in the sidebar
    Then NetworkManager eventually reports networking as enabled
    And the sidebar eventually shows global networking as enabled
    And the saved profile for "Test WiFi" eventually becomes available for activation in the sidebar

  @critical @CP_06 @wifi
  Scenario: Explain why hardware-blocked Wi-Fi is unavailable
    Given networking and the Wi-Fi software radio are enabled
    And "Test WiFi" has an inactive saved profile compatible with the test adapter
    And the profile will not connect automatically
    When Wi-Fi is blocked by hardware
    Then the sidebar eventually explains that Wi-Fi is blocked by hardware
    And no available Wi-Fi network can be activated
    And the saved profile for "Test WiFi" cannot be activated

  @ui @CP_06 @wifi
  Scenario Outline: Reflect the confirmed state in the corresponding switch
    Given networking and Wi-Fi are enabled
    And Wi-Fi is not hardware blocked
    When I turn <control> off in the sidebar
    Then the <control> switch eventually reflects the disabled state reported by NetworkManager
    When I turn <control> on in the sidebar
    Then the <control> switch eventually reflects the enabled state reported by NetworkManager

    Examples:
      | control           |
      | Wi-Fi             |
      | global networking |

  @ui @CP_06 @wifi
  Scenario: Display the hardware block in place of the Wi-Fi switch
    Given the sidebar is displayed in English
    And networking is enabled
    And NetworkManager reports the Wi-Fi hardware as disabled
    When I view the Wi-Fi controls in the sidebar
    Then the sidebar eventually shows "Wi-Fi hardware is disabled"
    And the Wi-Fi enable switch is absent
