#include "actions/wired_requests.h"

#include "actions/activation_watch.h"

#define WIRED_PROFILE_UUID "nm-sidebar-wired-profile-uuid"

struct _NetworkSidebarWiredRequests {
  GHashTable *by_device;
  GHashTable *reserved_profiles;
  NetworkSidebarActivationWatches *activation_watches;
  NetworkSidebarWiredNotify notify;
  gpointer user_data;
  gboolean stopped;
};

typedef struct {
  NetworkSidebarWiredRequests *owner;
  NetworkSidebarWiredTarget *command;
  NMRemoteConnection *display_profile;
  NMActiveConnection *accepted;
  char *reserved_uuid;
  char *disconnect_uuid;
} WiredRequest;

static void wired_request_free(gpointer data) {
  WiredRequest *request = data;

  network_sidebar_activation_watch_cancel(request->owner->activation_watches,
                                          request->command);
  g_signal_handlers_disconnect_by_data(request->command->device, request);
  if (request->accepted != NULL)
    g_signal_handlers_disconnect_by_data(request->accepted, request);
  if (request->reserved_uuid != NULL)
    g_hash_table_remove(request->owner->reserved_profiles,
                        request->reserved_uuid);
  g_free(request->reserved_uuid);
  g_free(request->disconnect_uuid);
  g_clear_object(&request->display_profile);
  g_clear_object(&request->accepted);
  network_sidebar_wired_target_unref(request->command);
  g_free(request);
}

NetworkSidebarWiredRequests *
network_sidebar_wired_requests_new(NetworkSidebarWiredNotify notify,
                                   gpointer user_data) {
  NetworkSidebarWiredRequests *requests =
      g_new0(NetworkSidebarWiredRequests, 1);
  requests->by_device = g_hash_table_new_full(g_direct_hash, g_direct_equal,
                                              NULL, wired_request_free);
  requests->reserved_profiles = g_hash_table_new(g_str_hash, g_str_equal);
  requests->activation_watches = network_sidebar_activation_watches_new();
  requests->notify = notify;
  requests->user_data = user_data;
  return requests;
}

void network_sidebar_wired_requests_stop(
    NetworkSidebarWiredRequests *requests) {
  requests->stopped = TRUE;
  g_hash_table_remove_all(requests->by_device);
}

void network_sidebar_wired_requests_free(
    NetworkSidebarWiredRequests *requests) {
  g_hash_table_unref(requests->by_device);
  network_sidebar_activation_watches_free(requests->activation_watches);
  g_hash_table_unref(requests->reserved_profiles);
  g_free(requests);
}

NetworkSidebarWiredPort
network_sidebar_wired_requests_get_port(NetworkSidebarWiredRequests *requests,
                                        NMClient *client, NMDevice *device) {
  const WiredRequest *pending =
      g_hash_table_lookup(requests->by_device, device);
  const char *preferred =
      g_object_get_data(G_OBJECT(device), WIRED_PROFILE_UUID);
  return network_sidebar_wired_port(
      client, device, preferred, requests->reserved_profiles,
      pending != NULL ? pending->command->action
                      : NETWORK_SIDEBAR_CONNECTION_ACTION_NONE,
      pending != NULL ? pending->display_profile : NULL);
}

static void finish_request(WiredRequest *request,
                           const NetworkSidebarConnectionUpdate *update) {
  NetworkSidebarWiredRequests *owner = request->owner;
  NetworkSidebarWiredTarget *command =
      network_sidebar_wired_target_ref(request->command);

  if (command->action == NETWORK_SIDEBAR_CONNECTION_DISCONNECT &&
      update->event == NETWORK_SIDEBAR_CONNECTION_SUCCEEDED)
    g_object_set_data_full(G_OBJECT(command->device), WIRED_PROFILE_UUID,
                           g_steal_pointer(&request->disconnect_uuid), g_free);
  g_hash_table_remove(owner->by_device, command->device);
  owner->notify(command, update, owner->user_data);
  network_sidebar_wired_target_unref(command);
}

static gboolean disconnect_complete(const WiredRequest *request) {
  NMActiveConnectionState state =
      nm_active_connection_get_state(request->accepted);
  NMActiveConnection *current =
      nm_device_get_active_connection(request->command->device);

  if (state == NM_ACTIVE_CONNECTION_STATE_DEACTIVATED ||
      nm_object_get_client(NM_OBJECT(request->accepted)) == NULL)
    return TRUE;
  if (current == request->accepted)
    return FALSE;
  /* The device may detach before the old activation stops claiming its
   * profile. Keep that profile as the reconnect target across this gap. */
  return current != NULL || state == NM_ACTIVE_CONNECTION_STATE_DEACTIVATING;
}

static gboolean finish_if_device_removed(WiredRequest *request) {
  if (nm_object_get_client(NM_OBJECT(request->command->device)) != NULL)
    return FALSE;
  NetworkSidebarConnectionUpdate removed = {
      .event = NETWORK_SIDEBAR_CONNECTION_DEVICE_REMOVED};
  finish_request(request, &removed);
  return TRUE;
}

static void reconcile_device(WiredRequest *request) {
  if (finish_if_device_removed(request))
    return;
  if (request->command->action == NETWORK_SIDEBAR_CONNECTION_DISCONNECT &&
      request->accepted != NULL && disconnect_complete(request)) {
    NetworkSidebarConnectionUpdate disconnected = {
        .event = NETWORK_SIDEBAR_CONNECTION_SUCCEEDED};
    finish_request(request, &disconnected);
  }
}

static void on_request_notify(GObject *object, GParamSpec *pspec,
                              gpointer data) {
  (void)object;
  (void)pspec;
  reconcile_device(data);
}

static void on_wired_activation(const NetworkSidebarConnectionUpdate *update,
                                gpointer data) {
  WiredRequest *request = data;
  if (update->event == NETWORK_SIDEBAR_CONNECTION_CANCELLED)
    return; /* The reservation is already being released. */
  if (finish_if_device_removed(request))
    return;
  if (update->event == NETWORK_SIDEBAR_CONNECTION_ACCEPTED)
    request->owner->notify(request->command, update, request->owner->user_data);
  else
    finish_request(request, update);
}

static gboolean target_matches(const NetworkSidebarWiredTarget *expected,
                               const NetworkSidebarWiredTarget *current) {
  return current->action != NETWORK_SIDEBAR_CONNECTION_ACTION_NONE &&
         expected->action == current->action &&
         expected->device == current->device &&
         expected->connect_profile == current->connect_profile &&
         expected->disconnect_target == current->disconnect_target;
}

NetworkSidebarWiredTarget *network_sidebar_wired_requests_try_begin(
    NetworkSidebarWiredRequests *requests, NMClient *client,
    const NetworkSidebarWiredTarget *expected) {
  if (requests->stopped)
    return NULL;

  const char *path = nm_object_get_path(NM_OBJECT(expected->device));
  NMDevice *device =
      path != NULL ? nm_client_get_device_by_path(client, path) : NULL;
  if (device == NULL)
    return NULL;

  NetworkSidebarWiredPort port =
      network_sidebar_wired_requests_get_port(requests, client, device);
  if (!target_matches(expected, &port.target))
    return NULL;

  NetworkSidebarWiredTarget *command =
      network_sidebar_wired_target_dup(&port.target);
  WiredRequest *request = g_new0(WiredRequest, 1);
  request->owner = requests;
  request->command = network_sidebar_wired_target_ref(command);
  g_set_object(&request->display_profile, port.display_profile);
  if (command->action == NETWORK_SIDEBAR_CONNECTION_DISCONNECT) {
    request->disconnect_uuid =
        g_strdup(nm_active_connection_get_uuid(port.active));
  } else if (command->action == NETWORK_SIDEBAR_CONNECTION_CONNECT_SAVED) {
    NMSettingConnection *setting = nm_connection_get_setting_connection(
        NM_CONNECTION(command->connect_profile));
    request->reserved_uuid =
        g_strdup(network_sidebar_wired_single_use_uuid(setting));
    if (request->reserved_uuid != NULL)
      g_hash_table_add(requests->reserved_profiles, request->reserved_uuid);
  }
  g_hash_table_insert(requests->by_device, device, request);
  g_signal_connect(device, "notify::client", G_CALLBACK(on_request_notify),
                   request);
  NetworkSidebarConnectionUpdate update = {
      .event = NETWORK_SIDEBAR_CONNECTION_ADMITTED, .action = command->action};
  requests->notify(command, &update, requests->user_data);
  request = g_hash_table_lookup(requests->by_device, device);
  if (request == NULL || request->command != command) {
    network_sidebar_wired_target_unref(command);
    return NULL;
  }
  return command;
}

void network_sidebar_wired_requests_replied(
    NetworkSidebarWiredRequests *requests,
    const NetworkSidebarWiredTarget *command, NMActiveConnection *active,
    const GError *error) {
  WiredRequest *request =
      g_hash_table_lookup(requests->by_device, command->device);
  if (request == NULL || request->command != command ||
      request->accepted != NULL)
    return;
  if (active == NULL) {
    NetworkSidebarConnectionUpdate rejected = {
        .event = NETWORK_SIDEBAR_CONNECTION_REJECTED, .error = error};
    finish_request(request, &rejected);
    return;
  }

  request->accepted = g_object_ref(active);
  if (command->action != NETWORK_SIDEBAR_CONNECTION_DISCONNECT) {
    network_sidebar_activation_watch_start(requests->activation_watches,
                                           request->command, active,
                                           on_wired_activation, request, NULL);
    return;
  }
  g_signal_connect(active, "notify::state", G_CALLBACK(on_request_notify),
                   request);
  g_signal_connect(active, "notify::client", G_CALLBACK(on_request_notify),
                   request);
  g_signal_connect(command->device, "notify::active-connection",
                   G_CALLBACK(on_request_notify), request);
  NetworkSidebarConnectionUpdate update = {
      .event = NETWORK_SIDEBAR_CONNECTION_ACCEPTED, .active = active};
  requests->notify(command, &update, requests->user_data);
  /* Notification can run user code and complete or replace this request. */
  request = g_hash_table_lookup(requests->by_device, command->device);
  if (request != NULL && request->command == command)
    reconcile_device(request);
}
