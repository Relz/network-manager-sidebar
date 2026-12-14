#include "data/wifi_auth.h"

gboolean network_sidebar_wifi_profile_matches(NMDeviceWifi *device,
                                              NMAccessPoint *ap,
                                              NMRemoteConnection *profile) {
  NMConnection *connection = NM_CONNECTION(profile);
  return nm_device_connection_valid(NM_DEVICE(device), connection) &&
         nm_access_point_connection_valid(ap, connection);
}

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
    /* A mixed-mode AP must not turn a saved enterprise profile into PSK. */
    NMSettingWirelessSecurity *security =
        nm_connection_get_setting_wireless_security(NM_CONNECTION(saved));
    if (security != NULL)
      configured = nm_setting_wireless_security_get_key_mgmt(security);
  }

  NM80211ApSecurityFlags rsn = nm_access_point_get_rsn_flags(ap);
  NM80211ApSecurityFlags flags = nm_access_point_get_wpa_flags(ap) | rsn;
  if ((flags & NM_802_11_AP_SEC_KEY_MGMT_SAE) &&
      (saved == NULL || g_strcmp0(configured, "sae") == 0))
    return "sae";
  /* NetworkManager also allows saved wpa-psk profiles on SAE-only APs. */
  if (((flags & NM_802_11_AP_SEC_KEY_MGMT_PSK) ||
       (rsn & NM_802_11_AP_SEC_KEY_MGMT_SAE)) &&
      (saved == NULL || g_strcmp0(configured, "wpa-psk") == 0))
    return "wpa-psk";
  return NULL;
}

NetworkSidebarWifiAuthRequest
network_sidebar_wifi_auth_request(NMDeviceWifi *device, NMAccessPoint *ap,
                                  NMRemoteConnection *saved) {
  NetworkSidebarWifiAuthRequest request = {
      .device = device, .ap = ap, .saved = saved};
  request.password_key_mgmt = password_key_mgmt(ap, saved);

  if (request.password_key_mgmt != NULL) {
    request.kind = NETWORK_SIDEBAR_WIFI_AUTH_PASSWORD;
    if (saved != NULL &&
        g_object_class_find_property(G_OBJECT_GET_CLASS(saved), "version-id"))
      g_object_get(saved, "version-id", &request.saved_version_id, NULL);
    return request;
  }

  if (saved != NULL &&
      (ap == NULL || nm_connection_get_uuid(NM_CONNECTION(saved)) != NULL))
    request.kind = NETWORK_SIDEBAR_WIFI_AUTH_EDIT_PROFILE;
  else
    request.kind = NETWORK_SIDEBAR_WIFI_AUTH_CREATE_PROFILE;
  return request;
}
