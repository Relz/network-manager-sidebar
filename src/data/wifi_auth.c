#include "data/wifi_auth.h"

const char *network_sidebar_wifi_password_error(const char *password) {
  if (password == NULL || *password == '\0')
    return "Password is required";
  if (g_utf8_strlen(password, -1) < NETWORK_SIDEBAR_WIFI_PASSWORD_MIN_LENGTH)
    return NETWORK_SIDEBAR_WIFI_PASSWORD_TOO_SHORT_MESSAGE;
  return NULL;
}

static const char *password_key_mgmt(NMAccessPoint *ap,
                                     NMRemoteConnection *saved) {
  if (ap == NULL)
    return NULL;

  const char *configured = NULL;
  if (saved != NULL) {
    NMSettingWirelessSecurity *security =
        nm_connection_get_setting_wireless_security(NM_CONNECTION(saved));
    if (security != NULL)
      configured = nm_setting_wireless_security_get_key_mgmt(security);
  }

  NM80211ApSecurityFlags flags =
      nm_access_point_get_wpa_flags(ap) | nm_access_point_get_rsn_flags(ap);
  if ((flags & NM_802_11_AP_SEC_KEY_MGMT_PSK) &&
      g_strcmp0(configured, "wpa-psk") == 0)
    return "wpa-psk";
  if (flags & NM_802_11_AP_SEC_KEY_MGMT_SAE)
    return "sae";
  if (flags & NM_802_11_AP_SEC_KEY_MGMT_PSK)
    return "wpa-psk";
  return NULL;
}

NetworkSidebarWifiAuthRequest
network_sidebar_wifi_auth_request(NMDeviceWifi *device, NMAccessPoint *ap,
                                  NMRemoteConnection *saved) {
  NetworkSidebarWifiAuthRequest request = {
      .device = device, .ap = ap, .saved = saved};
  request.password_key_mgmt = password_key_mgmt(ap, saved);

  if (request.password_key_mgmt != NULL)
    request.kind = NETWORK_SIDEBAR_WIFI_AUTH_PASSWORD;
  else if (saved != NULL &&
           (ap == NULL || nm_connection_get_uuid(NM_CONNECTION(saved)) != NULL))
    request.kind = NETWORK_SIDEBAR_WIFI_AUTH_EDIT_PROFILE;
  else
    request.kind = NETWORK_SIDEBAR_WIFI_AUTH_CREATE_PROFILE;
  return request;
}
