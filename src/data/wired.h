#ifndef NETWORK_SIDEBAR_DATA_WIRED_H
#define NETWORK_SIDEBAR_DATA_WIRED_H

#include "data/connection_state.h"

G_BEGIN_DECLS

typedef enum {
  NETWORK_SIDEBAR_WIRED_NOT_ETHERNET,
  NETWORK_SIDEBAR_WIRED_NO_CARRIER,
  NETWORK_SIDEBAR_WIRED_UNAVAILABLE,
  NETWORK_SIDEBAR_WIRED_DISCONNECTED,
  NETWORK_SIDEBAR_WIRED_CONNECTING,
  NETWORK_SIDEBAR_WIRED_CONNECTED,
  NETWORK_SIDEBAR_WIRED_DISCONNECTING,
} NetworkSidebarWiredState;

/* Only the target for the indicated action is set. */
typedef struct {
  NetworkSidebarConnectionAction action;
  NMDevice *device;
  NMRemoteConnection *connect_profile;
  NMActiveConnection *disconnect_target;
} NetworkSidebarWiredTarget;

/* The port and its target borrow their objects. A row can retain the target
 * independently for revalidation when clicked. */
typedef struct {
  NetworkSidebarWiredState state;
  NetworkSidebarWiredTarget target;
  NetworkSidebarConnectionAction pending_action;
  gboolean profile_busy;
  NMActiveConnection *active;
  NMRemoteConnection *display_profile;
} NetworkSidebarWiredPort;

/* reserved_profiles contains single-use UUIDs. pending_profile keeps the row
 * identifiable while an admitted command is waiting for the device to settle.
 */
NetworkSidebarWiredPort
network_sidebar_wired_port(NMClient *client, NMDevice *device,
                           const char *preferred_uuid,
                           GHashTable *reserved_profiles,
                           NetworkSidebarConnectionAction pending_action,
                           NMRemoteConnection *pending_profile);
NetworkSidebarWiredTarget *
network_sidebar_wired_target_dup(const NetworkSidebarWiredTarget *target);
/* ref/unref apply to owned copies, not to the port's borrowed target. */
NetworkSidebarWiredTarget *
network_sidebar_wired_target_ref(NetworkSidebarWiredTarget *target);
void network_sidebar_wired_target_unref(NetworkSidebarWiredTarget *target);
/* Borrowed UUID, or NULL if the profile permits multiple manual activations. */
const char *network_sidebar_wired_single_use_uuid(NMSettingConnection *setting);

G_END_DECLS

#endif
