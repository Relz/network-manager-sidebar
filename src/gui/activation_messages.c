#include "gui/activation_messages.h"

#include "data/labels.h"

static char *request_message(NetworkSidebarConnectionAction action,
                             const char *name) {
  switch (action) {
  case NETWORK_SIDEBAR_CONNECTION_CONNECT_SAVED:
    return g_strdup_printf("Connecting %s...", name);
  case NETWORK_SIDEBAR_CONNECTION_CREATE_AND_CONNECT:
    return g_strdup_printf("Connecting to %s...", name);
  case NETWORK_SIDEBAR_CONNECTION_DISCONNECT:
    return g_strdup_printf("Disconnecting %s...", name);
  case NETWORK_SIDEBAR_CONNECTION_ACTION_NONE:
    return NULL;
  }
  return NULL;
}

static char *error_message(NetworkSidebarConnectionAction action,
                           const char *name, const char *detail) {
  const char *reason = detail != NULL ? detail : "unknown error";
  switch (action) {
  case NETWORK_SIDEBAR_CONNECTION_CONNECT_SAVED:
    return g_strdup_printf("Could not connect %s: %s", name, reason);
  case NETWORK_SIDEBAR_CONNECTION_CREATE_AND_CONNECT:
    return g_strdup_printf("Could not connect to %s: %s", name, reason);
  case NETWORK_SIDEBAR_CONNECTION_DISCONNECT:
    return g_strdup_printf("Could not disconnect %s: %s", name, reason);
  case NETWORK_SIDEBAR_CONNECTION_ACTION_NONE:
    return NULL;
  }
  return NULL;
}

char *network_sidebar_connection_progress_message(
    NetworkSidebarConnectionAction action, const char *name,
    NMActiveConnection *active) {
  if (action == NETWORK_SIDEBAR_CONNECTION_DISCONNECT)
    return g_strdup_printf("Could not confirm disconnection of %s", name);
  g_autofree char *kind = network_sidebar_connection_type_label(
      nm_active_connection_get_connection_type(active));
  return g_strdup_printf("%s is still connecting: %s", kind, name);
}

char *network_sidebar_connection_update_message(
    NetworkSidebarConnectionAction action, const char *name,
    const NetworkSidebarConnectionUpdate *update) {
  switch (update->event) {
  case NETWORK_SIDEBAR_CONNECTION_ADMITTED:
    return request_message(action, name);
  case NETWORK_SIDEBAR_CONNECTION_ACCEPTED:
    if (action == NETWORK_SIDEBAR_CONNECTION_DISCONNECT)
      return NULL;
    return g_strdup_printf("Started connecting %s", name);
  case NETWORK_SIDEBAR_CONNECTION_REJECTED:
    return error_message(action, name,
                         update->error != NULL ? update->error->message : NULL);
  case NETWORK_SIDEBAR_CONNECTION_DEVICE_REMOVED:
    return error_message(action, name,
                         "the wired device is no longer available");
  case NETWORK_SIDEBAR_CONNECTION_SUCCEEDED: {
    if (action == NETWORK_SIDEBAR_CONNECTION_DISCONNECT)
      return g_strdup_printf("Disconnected %s", name);
    const char *connection_type =
        nm_active_connection_get_connection_type(update->active);
    g_autofree char *kind =
        network_sidebar_connection_type_label(connection_type);
    const char *verb =
        g_strcmp0(connection_type, NM_SETTING_WIREGUARD_SETTING_NAME) == 0
            ? "activated"
            : "connected";
    return g_strdup_printf("%s %s: %s", kind, verb, name);
  }
  case NETWORK_SIDEBAR_CONNECTION_ACTIVATION_LOST:
  case NETWORK_SIDEBAR_CONNECTION_ACTIVATION_FAILED: {
    NMActiveConnectionStateReason reason = update->reason;
    if (reason == NM_ACTIVE_CONNECTION_STATE_REASON_USER_DISCONNECTED)
      return NULL;
    if (update->event == NETWORK_SIDEBAR_CONNECTION_ACTIVATION_LOST)
      return error_message(action, name,
                           "the activation is no longer available");
    g_autofree char *kind = network_sidebar_connection_type_label(
        nm_active_connection_get_connection_type(update->active));
    if (reason == NM_ACTIVE_CONNECTION_STATE_REASON_NONE ||
        reason == NM_ACTIVE_CONNECTION_STATE_REASON_UNKNOWN)
      return g_strdup_printf("%s failed to connect: %s", kind, name);
    g_autofree char *reason_label = network_sidebar_enum_label(
        NM_TYPE_ACTIVE_CONNECTION_STATE_REASON, reason, "unknown reason");
    return g_strdup_printf("%s failed to connect: %s (%s)", kind, name,
                           reason_label);
  }
  case NETWORK_SIDEBAR_CONNECTION_AUTHENTICATION_REQUIRED:
    return g_strdup_printf("Wi-Fi authentication is required for %s", name);
  case NETWORK_SIDEBAR_CONNECTION_CANCELLED:
    return NULL;
  }
  return NULL;
}
