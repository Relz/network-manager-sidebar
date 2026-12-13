#ifndef NETWORK_SIDEBAR_ACTIONS_CONNECTION_EVENT_H
#define NETWORK_SIDEBAR_ACTIONS_CONNECTION_EVENT_H

#include "data/connection_state.h"
#include "data/wifi_auth.h"

G_BEGIN_DECLS

typedef enum {
  NETWORK_SIDEBAR_CONNECTION_ADMITTED,
  NETWORK_SIDEBAR_CONNECTION_ACCEPTED,
  NETWORK_SIDEBAR_CONNECTION_REJECTED,
  NETWORK_SIDEBAR_CONNECTION_SUCCEEDED,
  NETWORK_SIDEBAR_CONNECTION_ACTIVATION_FAILED,
  NETWORK_SIDEBAR_CONNECTION_ACTIVATION_LOST,
  /* Credentials are needed before a connection attempt can be admitted. */
  NETWORK_SIDEBAR_CONNECTION_AUTHENTICATION_REQUIRED,
  NETWORK_SIDEBAR_CONNECTION_DEVICE_REMOVED,
  NETWORK_SIDEBAR_CONNECTION_CANCELLED,
} NetworkSidebarConnectionEvent;

typedef struct {
  NetworkSidebarConnectionEvent event;
  /* Supplied at admission and with a credential request. */
  NetworkSidebarConnectionAction action;
  const char *name;
  /* Supplied with the method reply or observed activation outcome. */
  NMActiveConnection *active;
  NMActiveConnectionStateReason reason;
  const GError *error;
  /* Optional next step. A retry preserves the original failure event. */
  const NetworkSidebarWifiAuthRequest *wifi_auth;
} NetworkSidebarConnectionUpdate;

/* All fields are borrowed. request identifies one attempt until its terminal
 * update; it is NULL for a credential request preceding admission. */
typedef void (*NetworkSidebarConnectionNotify)(
    gconstpointer request, const NetworkSidebarConnectionUpdate *update,
    gpointer user_data);

G_END_DECLS

#endif
