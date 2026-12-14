#ifndef NETWORK_SIDEBAR_DATA_WIFI_AUTH_H
#define NETWORK_SIDEBAR_DATA_WIFI_AUTH_H

#include <NetworkManager.h>

G_BEGIN_DECLS

#define NETWORK_SIDEBAR_WIFI_PASSWORD_MIN_LENGTH 8
#define NETWORK_SIDEBAR_WIFI_PASSWORD_TOO_SHORT_MESSAGE                        \
  "Wi-Fi password must be at least " G_STRINGIFY(                              \
      NETWORK_SIDEBAR_WIFI_PASSWORD_MIN_LENGTH) " characters"

typedef enum {
  NETWORK_SIDEBAR_WIFI_AUTH_PASSWORD,
  NETWORK_SIDEBAR_WIFI_AUTH_EDIT_PROFILE,
  NETWORK_SIDEBAR_WIFI_AUTH_CREATE_PROFILE,
} NetworkSidebarWifiAuthKind;

typedef struct {
  NetworkSidebarWifiAuthKind kind;
  NMDeviceWifi *device;
  NMAccessPoint *ap;
  NMRemoteConnection *saved;
  /* Profile version when prompted, or zero if unavailable. */
  guint64 saved_version_id;
  /* Static key-management string for a password request only. */
  const char *password_key_mgmt;
} NetworkSidebarWifiAuthRequest;

gboolean network_sidebar_wifi_profile_matches(NMDeviceWifi *device,
                                              NMAccessPoint *ap,
                                              NMRemoteConnection *profile);
/* A static validation message, or NULL when the password can be submitted. */
const char *network_sidebar_wifi_password_error(const char *password);

/* The request borrows its objects. A saved profile can lack a visible AP. */
NetworkSidebarWifiAuthRequest
network_sidebar_wifi_auth_request(NMDeviceWifi *device, NMAccessPoint *ap,
                                  NMRemoteConnection *saved);

G_END_DECLS

#endif
