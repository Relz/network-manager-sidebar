#include "data/wired.h"

const char *
network_sidebar_wired_single_use_uuid(NMSettingConnection *setting) {
  NMConnectionMultiConnect multi =
      nm_setting_connection_get_multi_connect(setting);

  if (multi == NM_CONNECTION_MULTI_CONNECT_MANUAL_MULTIPLE ||
      multi == NM_CONNECTION_MULTI_CONNECT_MULTIPLE)
    return NULL;
  return nm_setting_connection_get_uuid(setting);
}

static gboolean profile_busy_elsewhere(NMClient *client,
                                       NMSettingConnection *setting,
                                       GHashTable *reserved_profiles) {
  const char *uuid = network_sidebar_wired_single_use_uuid(setting);

  if (uuid == NULL)
    return FALSE;
  /* Activating a single-use profile here would disconnect its other port. */
  return (reserved_profiles != NULL &&
          g_hash_table_contains(reserved_profiles, uuid)) ||
         network_sidebar_profile_uuid_in_use(client, uuid);
}

/* Keep a busy candidate for display when none can be activated. Only a port
 * without any candidate is eligible for first-use profile creation. */
typedef struct {
  NMRemoteConnection *available;
  NMRemoteConnection *busy;
} WiredProfiles;

static WiredProfiles available_profiles(NMClient *client, NMDevice *device,
                                        const char *preferred_uuid,
                                        GHashTable *reserved_profiles) {
  const GPtrArray *available = nm_device_get_available_connections(device);
  WiredProfiles profiles = {0};
  guint64 best_timestamp = 0;

  for (guint i = 0; available != NULL && i < available->len; i++) {
    NMRemoteConnection *profile = g_ptr_array_index(available, i);
    NMConnection *connection = NM_CONNECTION(profile);
    NMSettingConnection *setting =
        nm_connection_get_setting_connection(connection);
    const char *uuid = nm_connection_get_uuid(connection);
    gboolean preferred =
        preferred_uuid != NULL && g_strcmp0(uuid, preferred_uuid) == 0;
    guint64 timestamp;

    if (setting == NULL ||
        (!preferred &&
         !nm_connection_is_type(connection, NM_SETTING_WIRED_SETTING_NAME)))
      continue;
    if (profile_busy_elsewhere(client, setting, reserved_profiles)) {
      if (profiles.busy == NULL || preferred)
        profiles.busy = profile;
      continue;
    }
    if (preferred) {
      profiles.available = profile;
      return profiles;
    }
    timestamp = nm_setting_connection_get_timestamp(setting);
    if (profiles.available == NULL || timestamp > best_timestamp ||
        (timestamp == best_timestamp &&
         g_strcmp0(uuid, nm_connection_get_uuid(
                             NM_CONNECTION(profiles.available))) < 0)) {
      profiles.available = profile;
      best_timestamp = timestamp;
    }
  }
  /* AvailableConnections may lag a manual disconnect. Prefer the original
   * profile if it is still compatible with this port and free to use. */
  if (preferred_uuid != NULL) {
    NMRemoteConnection *previous =
        nm_client_get_connection_by_uuid(client, preferred_uuid);
    if (previous != NULL &&
        nm_device_connection_valid(device, NM_CONNECTION(previous))) {
      NMSettingConnection *setting =
          nm_connection_get_setting_connection(NM_CONNECTION(previous));
      if (setting != NULL) {
        if (profile_busy_elsewhere(client, setting, reserved_profiles))
          profiles.busy = previous;
        else
          profiles.available = previous;
      }
    }
  }
  return profiles;
}

static NetworkSidebarWiredState
observed_state(NMClient *client, NMDevice *device, NMActiveConnection *active) {
  NMDeviceState state;
  NMActiveConnectionState active_state;

  if (nm_device_get_device_type(device) != NM_DEVICE_TYPE_ETHERNET)
    return NETWORK_SIDEBAR_WIRED_NOT_ETHERNET;
  if (!(nm_device_get_interface_flags(device) &
        NM_DEVICE_INTERFACE_FLAG_CARRIER))
    return NETWORK_SIDEBAR_WIRED_NO_CARRIER;
  if (!nm_client_networking_get_enabled(client) ||
      !nm_device_get_managed(device))
    return NETWORK_SIDEBAR_WIRED_UNAVAILABLE;

  state = nm_device_get_state(device);
  active_state = active != NULL ? nm_active_connection_get_state(active)
                                : NM_ACTIVE_CONNECTION_STATE_UNKNOWN;
  if (state == NM_DEVICE_STATE_DEACTIVATING ||
      active_state == NM_ACTIVE_CONNECTION_STATE_DEACTIVATING)
    return NETWORK_SIDEBAR_WIRED_DISCONNECTING;
  if (state == NM_DEVICE_STATE_ACTIVATED &&
      active_state == NM_ACTIVE_CONNECTION_STATE_ACTIVATED)
    return NETWORK_SIDEBAR_WIRED_CONNECTED;
  if (active_state == NM_ACTIVE_CONNECTION_STATE_ACTIVATING ||
      (state >= NM_DEVICE_STATE_PREPARE && state <= NM_DEVICE_STATE_ACTIVATED))
    return NETWORK_SIDEBAR_WIRED_CONNECTING;
  if (active == NULL && (state == NM_DEVICE_STATE_DISCONNECTED ||
                         state == NM_DEVICE_STATE_FAILED))
    return NETWORK_SIDEBAR_WIRED_DISCONNECTED;
  return NETWORK_SIDEBAR_WIRED_UNAVAILABLE;
}

NetworkSidebarWiredPort
network_sidebar_wired_port(NMClient *client, NMDevice *device,
                           const char *preferred_uuid,
                           GHashTable *reserved_profiles,
                           NetworkSidebarConnectionAction pending_action,
                           NMRemoteConnection *pending_profile) {
  NetworkSidebarWiredPort port = {.target.device = device,
                                  .active =
                                      nm_device_get_active_connection(device),
                                  .pending_action = pending_action};
  port.state = observed_state(client, device, port.active);
  if (port.state == NETWORK_SIDEBAR_WIRED_NOT_ETHERNET ||
      port.state == NETWORK_SIDEBAR_WIRED_NO_CARRIER)
    return port;

  if (port.active != NULL) {
    port.display_profile = nm_active_connection_get_connection(port.active);
    if (pending_action == NETWORK_SIDEBAR_CONNECTION_ACTION_NONE &&
        port.state == NETWORK_SIDEBAR_WIRED_CONNECTED) {
      port.target.action = NETWORK_SIDEBAR_CONNECTION_DISCONNECT;
      port.target.disconnect_target = port.active;
    }
  } else if (pending_action != NETWORK_SIDEBAR_CONNECTION_ACTION_NONE) {
    port.display_profile = pending_profile;
  } else {
    WiredProfiles profiles =
        available_profiles(client, device, preferred_uuid, reserved_profiles);
    if (profiles.available != NULL) {
      port.display_profile = profiles.available;
      if (port.state == NETWORK_SIDEBAR_WIRED_DISCONNECTED) {
        port.target.action = NETWORK_SIDEBAR_CONNECTION_CONNECT_SAVED;
        port.target.connect_profile = profiles.available;
      }
    } else if (profiles.busy != NULL) {
      port.display_profile = profiles.busy;
      port.profile_busy = TRUE;
    } else if (port.state == NETWORK_SIDEBAR_WIRED_DISCONNECTED) {
      port.target.action = NETWORK_SIDEBAR_CONNECTION_CREATE_AND_CONNECT;
    }
  }
  return port;
}

NetworkSidebarWiredTarget *
network_sidebar_wired_target_dup(const NetworkSidebarWiredTarget *target) {
  NetworkSidebarWiredTarget *copy = g_rc_box_new0(NetworkSidebarWiredTarget);
  copy->action = target->action;
  copy->device = g_object_ref(target->device);
  g_set_object(&copy->connect_profile, target->connect_profile);
  g_set_object(&copy->disconnect_target, target->disconnect_target);
  return copy;
}

NetworkSidebarWiredTarget *
network_sidebar_wired_target_ref(NetworkSidebarWiredTarget *target) {
  return g_rc_box_acquire(target);
}

static void wired_target_clear(gpointer data) {
  NetworkSidebarWiredTarget *target = data;
  g_object_unref(target->device);
  g_clear_object(&target->connect_profile);
  g_clear_object(&target->disconnect_target);
}

void network_sidebar_wired_target_unref(NetworkSidebarWiredTarget *target) {
  g_rc_box_release_full(target, wired_target_clear);
}
