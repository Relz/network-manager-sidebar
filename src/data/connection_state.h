#ifndef NETWORK_SIDEBAR_DATA_CONNECTION_STATE_H
#define NETWORK_SIDEBAR_DATA_CONNECTION_STATE_H

#include <NetworkManager.h>

G_BEGIN_DECLS

typedef enum {
  NETWORK_SIDEBAR_ROW_STATE_NONE,
  NETWORK_SIDEBAR_ROW_STATE_ACTIVE,
  NETWORK_SIDEBAR_ROW_STATE_CONNECTING,
  NETWORK_SIDEBAR_ROW_STATE_FAILED,
  NETWORK_SIDEBAR_ROW_STATE_DISCONNECTED,
} NetworkSidebarRowState;

typedef enum {
  NETWORK_SIDEBAR_CONNECTION_ACTION_NONE,
  NETWORK_SIDEBAR_CONNECTION_CONNECT_SAVED,
  NETWORK_SIDEBAR_CONNECTION_CREATE_AND_CONNECT,
  NETWORK_SIDEBAR_CONNECTION_DISCONNECT,
} NetworkSidebarConnectionAction;

/* Borrowed, including a connection that has started deactivating. */
NMActiveConnection *network_sidebar_active_connection_by_uuid(NMClient *client,
                                                              const char *uuid);
/* An activation still claims its profile until it starts deactivating. */
gboolean network_sidebar_profile_uuid_in_use(NMClient *client,
                                             const char *uuid);
NetworkSidebarRowState
network_sidebar_connection_row_state(NMActiveConnection *active);
NetworkSidebarRowState
network_sidebar_device_row_state(NMDevice *device, NMActiveConnection *active);
NetworkSidebarRowState
network_sidebar_vpn_row_state(NMActiveConnection *active);

G_END_DECLS

#endif
