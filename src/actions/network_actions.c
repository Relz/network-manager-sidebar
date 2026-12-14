#include "actions/network_actions.h"

#include "actions/activation_watch.h"
#include "actions/wired_requests.h"
#include "data/connection_state.h"
#include "data/labels.h"
#include "data/wifi_auth.h"

#include <string.h>

#define WIFI_SCAN_THROTTLE_SECONDS 15

struct _NetworkSidebarActions {
  gint ref_count;
  NMClient *client;
  gboolean stopped;
  NetworkSidebarMessageCallback message;
  NetworkSidebarScheduleRefreshCallback schedule_refresh;
  NetworkSidebarRequestEditorCallback request_editor;
  gpointer user_data;
  gboolean wifi_scan_in_progress;
  guint wifi_scan_pending_requests;
  guint wifi_scan_settle_source;
  char *wifi_scan_error;
  gint64 last_scan_us;
  NetworkSidebarActivationWatches *activation_watches;
  NetworkSidebarWiredRequests *wired_requests;
  NetworkSidebarConnectionNotify connection_notify;
  gpointer connection_notify_data;
};

typedef struct {
  NetworkSidebarActions *actions;
  char *name;
} AsyncAction;

typedef struct {
  AsyncAction *async;
  NetworkSidebarConnectionAction action;
  gboolean retry_auth;
  char *temp_uuid;
  NMDeviceWifi *device;
  NMAccessPoint *ap;
  NMRemoteConnection *saved;
} WifiActivation;

static void toast(NetworkSidebarActions *actions, const char *message);
static void schedule_refresh(NetworkSidebarActions *actions, guint delay_ms);
static void on_wired_update(const NetworkSidebarWiredTarget *command,
                            const NetworkSidebarConnectionUpdate *update,
                            gpointer user_data);

NetworkSidebarActions *network_sidebar_actions_new(
    NMClient *client, NetworkSidebarMessageCallback message_cb,
    NetworkSidebarScheduleRefreshCallback schedule_refresh_cb,
    NetworkSidebarRequestEditorCallback request_editor_cb, gpointer user_data) {
  NetworkSidebarActions *actions = g_new0(NetworkSidebarActions, 1);
  actions->ref_count = 1;
  actions->client = g_object_ref(client);
  actions->message = message_cb;
  actions->schedule_refresh = schedule_refresh_cb;
  actions->request_editor = request_editor_cb;
  actions->user_data = user_data;
  actions->activation_watches = network_sidebar_activation_watches_new();
  actions->wired_requests =
      network_sidebar_wired_requests_new(on_wired_update, actions);
  return actions;
}

NetworkSidebarActions *
network_sidebar_actions_ref(NetworkSidebarActions *actions) {
  g_atomic_int_inc(&actions->ref_count);
  return actions;
}

void network_sidebar_actions_unref(NetworkSidebarActions *actions) {
  if (actions == NULL)
    return;
  if (!g_atomic_int_dec_and_test(&actions->ref_count))
    return;
  if (actions->wifi_scan_settle_source != 0)
    g_source_remove(actions->wifi_scan_settle_source);
  g_free(actions->wifi_scan_error);
  g_clear_pointer(&actions->activation_watches,
                  network_sidebar_activation_watches_free);
  network_sidebar_wired_requests_free(actions->wired_requests);
  g_clear_object(&actions->client);
  g_free(actions);
}

void network_sidebar_actions_stop(NetworkSidebarActions *actions) {
  actions->stopped = TRUE;
  actions->message = NULL;
  actions->schedule_refresh = NULL;
  actions->request_editor = NULL;
  actions->connection_notify = NULL;
  actions->connection_notify_data = NULL;
  network_sidebar_wired_requests_stop(actions->wired_requests);
  /* A pending activation retains actions through its callback data. */
  g_clear_pointer(&actions->activation_watches,
                  network_sidebar_activation_watches_free);
}

void network_sidebar_actions_set_connection_notify(
    NetworkSidebarActions *actions, NetworkSidebarConnectionNotify notify,
    gpointer user_data) {
  actions->connection_notify = notify;
  actions->connection_notify_data = user_data;
}

static AsyncAction *async_action_new(NetworkSidebarActions *actions,
                                     const char *name) {
  AsyncAction *async = g_new0(AsyncAction, 1);
  async->actions = network_sidebar_actions_ref(actions);
  async->name = g_strdup(name != NULL ? name : "connection");
  return async;
}

static void async_action_free(gpointer data) {
  AsyncAction *async = data;
  network_sidebar_actions_unref(async->actions);
  g_free(async->name);
  g_free(async);
}

static void notify_connection(NetworkSidebarActions *actions,
                              gconstpointer request,
                              const NetworkSidebarConnectionUpdate *update) {
  if (actions->connection_notify != NULL)
    actions->connection_notify(request, update,
                               actions->connection_notify_data);
}

static void connection_admitted(AsyncAction *async,
                                NetworkSidebarConnectionAction action) {
  NetworkSidebarConnectionUpdate update = {
      .event = NETWORK_SIDEBAR_CONNECTION_ADMITTED,
      .action = action,
      .name = async->name};
  notify_connection(async->actions, async, &update);
}

static WifiActivation *
wifi_activation_new(NetworkSidebarActions *actions, const char *name,
                    NMDeviceWifi *device, NMAccessPoint *ap,
                    NMRemoteConnection *saved, gboolean retry_auth) {
  WifiActivation *wifi = g_new0(WifiActivation, 1);
  wifi->async = async_action_new(actions, name);
  wifi->device = g_object_ref(device);
  wifi->retry_auth = retry_auth;
  g_set_object(&wifi->ap, ap);
  g_set_object(&wifi->saved, saved);
  wifi->action = saved != NULL ? NETWORK_SIDEBAR_CONNECTION_CONNECT_SAVED
                               : NETWORK_SIDEBAR_CONNECTION_CREATE_AND_CONNECT;
  connection_admitted(wifi->async, wifi->action);
  return wifi;
}

static void wifi_activation_free(gpointer data) {
  WifiActivation *wifi = data;
  async_action_free(wifi->async);
  g_object_unref(wifi->device);
  g_clear_object(&wifi->ap);
  g_clear_object(&wifi->saved);
  g_free(wifi->temp_uuid);
  g_free(wifi);
}

static gboolean ap_has_ssid(NMAccessPoint *ap) {
  GBytes *ssid;
  gsize length = 0;

  if (ap == NULL)
    return FALSE;
  ssid = nm_access_point_get_ssid(ap);
  if (ssid == NULL)
    return FALSE;
  g_bytes_get_data(ssid, &length);
  return length > 0;
}

static gboolean ap_is_secure(NMAccessPoint *ap) {
  return (nm_access_point_get_flags(ap) & NM_802_11_AP_FLAGS_PRIVACY) != 0 ||
         nm_access_point_get_wpa_flags(ap) != NM_802_11_AP_SEC_NONE ||
         nm_access_point_get_rsn_flags(ap) != NM_802_11_AP_SEC_NONE;
}

static gboolean ap_has_security(NMAccessPoint *ap,
                                NM80211ApSecurityFlags flag) {
  NM80211ApSecurityFlags security =
      nm_access_point_get_wpa_flags(ap) | nm_access_point_get_rsn_flags(ap);
  return (security & flag) != 0;
}

static gboolean ap_supports_owe(NMAccessPoint *ap) {
  return ap_has_security(ap, NM_802_11_AP_SEC_KEY_MGMT_OWE) ||
         ap_has_security(ap, NM_802_11_AP_SEC_KEY_MGMT_OWE_TM);
}

static char *access_point_context(NMAccessPoint *ap) {
  g_autoptr(GString) parts = g_string_new(NULL);
  const char *bssid = nm_access_point_get_bssid(ap);
  guint32 frequency = nm_access_point_get_frequency(ap);

  if (bssid != NULL && *bssid != '\0')
    g_string_append_printf(parts, "BSSID %s", bssid);
  if (frequency != 0) {
    if (parts->len > 0)
      g_string_append(parts, " - ");
    g_string_append_printf(parts, "%u MHz", frequency);
  }
  return parts->len > 0 ? g_string_free(g_steal_pointer(&parts), FALSE) : NULL;
}

static const char *wifi_connection_mode(NMAccessPoint *ap) {
  switch (nm_access_point_get_mode(ap)) {
  case NM_802_11_MODE_ADHOC:
    return NM_SETTING_WIRELESS_MODE_ADHOC;
  case NM_802_11_MODE_INFRA:
    return NM_SETTING_WIRELESS_MODE_INFRA;
  case NM_802_11_MODE_MESH:
    return NM_SETTING_WIRELESS_MODE_MESH;
  default:
    return NULL;
  }
}

static NMConnection *create_wifi_connection(NMAccessPoint *ap,
                                            const char *key_mgmt,
                                            const char *password,
                                            char **out_uuid) {
  g_autofree char *ssid = network_sidebar_ap_ssid_text(ap);
  g_autofree char *uuid = nm_utils_uuid_generate();
  NMConnection *connection = nm_simple_connection_new();
  NMSetting *s_con = nm_setting_connection_new();
  NMSetting *s_wifi = nm_setting_wireless_new();
  NMSetting *s_ip4 = nm_setting_ip4_config_new();
  NMSetting *s_ip6 = nm_setting_ip6_config_new();
  GBytes *ssid_bytes = nm_access_point_get_ssid(ap);
  const char *mode = wifi_connection_mode(ap);

  g_object_set(s_con, NM_SETTING_CONNECTION_ID, ssid,
               NM_SETTING_CONNECTION_UUID, uuid, NM_SETTING_CONNECTION_TYPE,
               NM_SETTING_WIRELESS_SETTING_NAME,
               NM_SETTING_CONNECTION_AUTOCONNECT, TRUE, NULL);
  g_object_set(s_wifi, NM_SETTING_WIRELESS_SSID, ssid_bytes,
               NM_SETTING_WIRELESS_MODE, mode, NULL);
  g_object_set(s_ip4, NM_SETTING_IP_CONFIG_METHOD,
               NM_SETTING_IP4_CONFIG_METHOD_AUTO, NULL);
  g_object_set(s_ip6, NM_SETTING_IP_CONFIG_METHOD,
               NM_SETTING_IP6_CONFIG_METHOD_AUTO, NULL);

  nm_connection_add_setting(connection, s_con);
  nm_connection_add_setting(connection, s_wifi);
  nm_connection_add_setting(connection, s_ip4);
  nm_connection_add_setting(connection, s_ip6);

  if (key_mgmt != NULL) {
    NMSetting *s_security = nm_setting_wireless_security_new();
    g_object_set(s_security, NM_SETTING_WIRELESS_SECURITY_KEY_MGMT, key_mgmt,
                 NULL);
    if (password != NULL)
      g_object_set(s_security, NM_SETTING_WIRELESS_SECURITY_PSK, password,
                   NULL);
    nm_connection_add_setting(connection, s_security);
  }

  if (out_uuid != NULL)
    *out_uuid = g_strdup(uuid);
  return connection;
}

typedef struct {
  NetworkSidebarActions *actions;
  char *uuid;
  char *ssid;
  guint retries;
} TemporaryWifiCleanup;

static void temporary_wifi_cleanup_attempt(TemporaryWifiCleanup *cleanup);

static void temporary_wifi_cleanup_free(TemporaryWifiCleanup *cleanup) {
  if (cleanup == NULL)
    return;
  network_sidebar_actions_unref(cleanup->actions);
  g_free(cleanup->uuid);
  g_free(cleanup->ssid);
  g_free(cleanup);
}

static void temporary_wifi_cleanup_delete_finish_cb(GObject *source,
                                                    GAsyncResult *result,
                                                    gpointer user_data) {
  TemporaryWifiCleanup *cleanup = user_data;
  g_autoptr(GError) error = NULL;

  if (!nm_remote_connection_delete_finish(NM_REMOTE_CONNECTION(source), result,
                                          &error)) {
    g_autofree char *message =
        g_strdup_printf("Could not remove failed Wi-Fi profile for %s: %s",
                        cleanup->ssid != NULL ? cleanup->ssid : "Wi-Fi network",
                        error != NULL ? error->message : "unknown error");
    toast(cleanup->actions, message);
  }
  schedule_refresh(cleanup->actions, 700);
  temporary_wifi_cleanup_free(cleanup);
}

static gboolean temporary_wifi_cleanup_retry_cb(gpointer user_data) {
  temporary_wifi_cleanup_attempt(user_data);
  return G_SOURCE_REMOVE;
}

static void temporary_wifi_cleanup_attempt(TemporaryWifiCleanup *cleanup) {
  NMRemoteConnection *connection =
      nm_client_get_connection_by_uuid(cleanup->actions->client, cleanup->uuid);

  if (connection == NULL) {
    if (cleanup->retries > 0) {
      cleanup->retries--;
      g_timeout_add(250, temporary_wifi_cleanup_retry_cb, cleanup);
    } else {
      temporary_wifi_cleanup_free(cleanup);
    }
    return;
  }

  if (g_strcmp0(nm_connection_get_connection_type(NM_CONNECTION(connection)),
                NM_SETTING_WIRELESS_SETTING_NAME) != 0) {
    temporary_wifi_cleanup_free(cleanup);
    return;
  }

  /* A late failure from the original attempt must not delete a profile that
   * NetworkManager has already started using again. */
  if (network_sidebar_profile_uuid_in_use(cleanup->actions->client,
                                          cleanup->uuid)) {
    temporary_wifi_cleanup_free(cleanup);
    return;
  }
  nm_remote_connection_delete_async(
      connection, NULL, temporary_wifi_cleanup_delete_finish_cb, cleanup);
}

static void cleanup_temporary_wifi_profile(NetworkSidebarActions *actions,
                                           const char *uuid, const char *ssid) {
  TemporaryWifiCleanup *cleanup;

  if (uuid == NULL)
    return;

  cleanup = g_new0(TemporaryWifiCleanup, 1);
  cleanup->actions = network_sidebar_actions_ref(actions);
  cleanup->uuid = g_strdup(uuid);
  cleanup->ssid = g_strdup(ssid);
  cleanup->retries = 8;
  temporary_wifi_cleanup_attempt(cleanup);
}

static gboolean
reason_looks_like_auth_failure(NMActiveConnectionStateReason reason) {
  return reason == NM_ACTIVE_CONNECTION_STATE_REASON_LOGIN_FAILED ||
         reason == NM_ACTIVE_CONNECTION_STATE_REASON_NO_SECRETS;
}

static gboolean error_looks_like_auth_failure(const GError *error) {
  g_autofree char *lower = NULL;

  if (error == NULL || error->message == NULL)
    return FALSE;
  lower = g_ascii_strdown(error->message, -1);
  return strstr(lower, "secret") != NULL || strstr(lower, "password") != NULL ||
         strstr(lower, "psk") != NULL || strstr(lower, "802.1x") != NULL ||
         strstr(lower, "supplicant") != NULL || strstr(lower, "login") != NULL;
}

static void wifi_activation_failed(const WifiActivation *wifi,
                                   gboolean auth_failure,
                                   NetworkSidebarConnectionUpdate update,
                                   guint refresh_delay_ms) {
  AsyncAction *async = wifi->async;
  NetworkSidebarActions *actions = async->actions;
  NetworkSidebarWifiAuthRequest request;
  cleanup_temporary_wifi_profile(actions, wifi->temp_uuid, async->name);
  if (wifi->retry_auth && auth_failure) {
    request =
        network_sidebar_wifi_auth_request(wifi->device, wifi->ap, wifi->saved);
    update.wifi_auth = &request;
    update.action = wifi->action;
    update.name = async->name;
    refresh_delay_ms = MIN(refresh_delay_ms, 1000);
  }
  notify_connection(actions, async, &update);
  schedule_refresh(actions, refresh_delay_ms);
}

static void on_activation_update(const NetworkSidebarConnectionUpdate *update,
                                 gpointer user_data) {
  AsyncAction *async = user_data;
  notify_connection(async->actions, async, update);
  if (update->event != NETWORK_SIDEBAR_CONNECTION_ACCEPTED &&
      update->event != NETWORK_SIDEBAR_CONNECTION_CANCELLED)
    schedule_refresh(async->actions, 500);
}

static void
on_wifi_activation_update(const NetworkSidebarConnectionUpdate *update,
                          gpointer user_data) {
  WifiActivation *wifi = user_data;
  if (update->event == NETWORK_SIDEBAR_CONNECTION_ACTIVATION_FAILED) {
    wifi_activation_failed(wifi, reason_looks_like_auth_failure(update->reason),
                           *update, 500);
    return;
  }
  on_activation_update(update, wifi->async);
}

static void toast(NetworkSidebarActions *actions, const char *message) {
  if (actions->message != NULL)
    actions->message(message, actions->user_data);
}

static void schedule_refresh(NetworkSidebarActions *actions, guint delay_ms) {
  if (actions->schedule_refresh != NULL)
    actions->schedule_refresh(delay_ms, actions->user_data);
}

void network_sidebar_actions_schedule_refresh(NetworkSidebarActions *actions,
                                              guint delay_ms) {
  schedule_refresh(actions, delay_ms);
}

gboolean network_sidebar_actions_get_wifi_scan_in_progress(
    NetworkSidebarActions *actions) {
  return actions != NULL && actions->wifi_scan_in_progress;
}

const char *
network_sidebar_actions_get_wifi_scan_error(NetworkSidebarActions *actions) {
  return actions != NULL ? actions->wifi_scan_error : NULL;
}

void network_sidebar_actions_set_networking_enabled(
    NetworkSidebarActions *actions, gboolean enabled) {
  g_autoptr(GError) error = NULL;
  gboolean changed;

  changed = nm_client_networking_set_enabled(actions->client, enabled, &error);
  if (error != NULL) {
    g_autofree char *message = g_strdup_printf(
        "Could not change networking state: %s", error->message);
    toast(actions, message);
    schedule_refresh(actions, 500);
    return;
  }
  if (!changed) {
    g_autofree char *message =
        g_strdup_printf("NetworkManager rejected the request to %s networking",
                        enabled ? "enable" : "disable");
    toast(actions, message);
    schedule_refresh(actions, 500);
    return;
  }

  toast(actions, enabled ? "Networking enabled" : "Networking disabled");
  schedule_refresh(actions, 500);
}

typedef struct {
  NetworkSidebarActions *actions;
  gboolean enabled;
} WifiVerify;

static gboolean verify_wifi_state_cb(gpointer user_data) {
  WifiVerify *verify = user_data;
  gboolean hardware_enabled =
      nm_client_wireless_hardware_get_enabled(verify->actions->client);
  gboolean wireless_enabled =
      nm_client_wireless_get_enabled(verify->actions->client);

  if (verify->enabled && !hardware_enabled)
    toast(verify->actions, "Could not enable Wi-Fi: check airplane mode or the "
                           "wireless hardware switch");
  else if (wireless_enabled != verify->enabled) {
    g_autofree char *message =
        g_strdup_printf("NetworkManager rejected the request to %s Wi-Fi",
                        verify->enabled ? "enable" : "disable");
    toast(verify->actions, message);
  }
  schedule_refresh(verify->actions, 500);
  network_sidebar_actions_unref(verify->actions);
  g_free(verify);
  return G_SOURCE_REMOVE;
}

void network_sidebar_actions_set_wireless_enabled(
    NetworkSidebarActions *actions, gboolean enabled) {
  WifiVerify *verify;

  nm_client_wireless_set_enabled(actions->client, enabled);
  toast(actions, enabled ? "Turning Wi-Fi on..." : "Turning Wi-Fi off...");
  schedule_refresh(actions, 500);

  verify = g_new0(WifiVerify, 1);
  verify->actions = network_sidebar_actions_ref(actions);
  verify->enabled = enabled;
  g_timeout_add(1200, verify_wifi_state_cb, verify);
}

static gboolean finish_scan_settle_cb(gpointer user_data) {
  NetworkSidebarActions *actions = user_data;
  actions->wifi_scan_settle_source = 0;
  actions->wifi_scan_in_progress = FALSE;
  g_clear_pointer(&actions->wifi_scan_error, g_free);
  schedule_refresh(actions, 1);
  network_sidebar_actions_unref(actions);
  return G_SOURCE_REMOVE;
}

static void finish_scan_request_cb(GObject *source, GAsyncResult *result,
                                   gpointer user_data) {
  NetworkSidebarActions *actions = user_data;
  g_autoptr(GError) error = NULL;

  if (!nm_device_wifi_request_scan_finish(NM_DEVICE_WIFI(source), result,
                                          &error)) {
    const char *iface = nm_device_get_iface(NM_DEVICE(source));
    g_autofree char *message = g_strdup_printf(
        "Could not scan %s: %s", iface != NULL ? iface : "Wi-Fi",
        error != NULL ? error->message : "unknown error");
    g_free(actions->wifi_scan_error);
    actions->wifi_scan_error = g_strdup(message);
    toast(actions, message);
  }

  if (actions->wifi_scan_pending_requests > 0)
    actions->wifi_scan_pending_requests--;
  if (actions->wifi_scan_pending_requests == 0 &&
      actions->wifi_scan_settle_source == 0)
    actions->wifi_scan_settle_source = g_timeout_add(
        1800, finish_scan_settle_cb, network_sidebar_actions_ref(actions));
  network_sidebar_actions_unref(actions);
}

void network_sidebar_actions_request_scan(NetworkSidebarActions *actions) {
  const GPtrArray *devices;
  gboolean requested = FALSE;
  gint64 now = g_get_monotonic_time();

  if (actions->wifi_scan_in_progress)
    return;
  if (actions->last_scan_us != 0 &&
      now - actions->last_scan_us < WIFI_SCAN_THROTTLE_SECONDS * G_USEC_PER_SEC)
    return;

  devices = nm_client_get_devices(actions->client);
  for (guint i = 0; devices != NULL && i < devices->len; i++) {
    NMDevice *device = g_ptr_array_index((GPtrArray *)devices, i);

    if (nm_device_get_device_type(device) != NM_DEVICE_TYPE_WIFI)
      continue;
    requested = TRUE;
  }

  if (!requested)
    return;

  actions->last_scan_us = now;
  actions->wifi_scan_in_progress = TRUE;
  actions->wifi_scan_pending_requests = 0;
  g_clear_pointer(&actions->wifi_scan_error, g_free);
  if (actions->wifi_scan_settle_source != 0) {
    g_source_remove(actions->wifi_scan_settle_source);
    actions->wifi_scan_settle_source = 0;
  }
  schedule_refresh(actions, 1);

  for (guint i = 0; devices != NULL && i < devices->len; i++) {
    NMDevice *device = g_ptr_array_index((GPtrArray *)devices, i);

    if (nm_device_get_device_type(device) != NM_DEVICE_TYPE_WIFI)
      continue;
    actions->wifi_scan_pending_requests++;
    nm_device_wifi_request_scan_async(NM_DEVICE_WIFI(device), NULL,
                                      finish_scan_request_cb,
                                      network_sidebar_actions_ref(actions));
  }
}

static void activation_started(AsyncAction *async, NMActiveConnection *active,
                               NetworkSidebarActivationNotify notify,
                               gpointer data, GDestroyNotify destroy,
                               guint refresh_delay_ms) {
  /* The watch can finish synchronously and release async. */
  g_autoptr(NetworkSidebarActions) actions =
      network_sidebar_actions_ref(async->actions);
  network_sidebar_activation_watch_start(actions->activation_watches, active,
                                         active, notify, data, destroy);
  schedule_refresh(actions, refresh_delay_ms);
}

static void activate_finish_cb(GObject *source, GAsyncResult *result,
                               gpointer user_data) {
  AsyncAction *async = user_data;
  g_autoptr(GError) error = NULL;
  g_autoptr(NMActiveConnection) active =
      nm_client_activate_connection_finish(NM_CLIENT(source), result, &error);
  if (active != NULL) {
    activation_started(async, active, on_activation_update, async,
                       async_action_free, 1000);
    return;
  }
  NetworkSidebarConnectionUpdate rejected = {
      .event = NETWORK_SIDEBAR_CONNECTION_REJECTED, .error = error};
  notify_connection(async->actions, async, &rejected);
  schedule_refresh(async->actions, 1000);
  async_action_free(async);
}

void network_sidebar_actions_activate_connection(NetworkSidebarActions *actions,
                                                 NMConnection *connection,
                                                 NMDevice *device,
                                                 const char *specific_object) {
  g_autofree char *name =
      network_sidebar_connection_name(connection, "connection");
  AsyncAction *async = async_action_new(actions, name);

  connection_admitted(async, NETWORK_SIDEBAR_CONNECTION_CONNECT_SAVED);
  nm_client_activate_connection_async(actions->client, connection, device,
                                      specific_object, NULL, activate_finish_cb,
                                      async);
}

NetworkSidebarWiredPort
network_sidebar_actions_get_wired_port(NetworkSidebarActions *actions,
                                       NMDevice *device) {
  return network_sidebar_wired_requests_get_port(actions->wired_requests,
                                                 actions->client, device);
}

static void on_wired_update(const NetworkSidebarWiredTarget *command,
                            const NetworkSidebarConnectionUpdate *update,
                            gpointer user_data) {
  g_autoptr(NetworkSidebarActions) actions =
      network_sidebar_actions_ref(user_data);
  NetworkSidebarConnectionUpdate notice = *update;
  g_autofree char *name = NULL;
  if (update->event == NETWORK_SIDEBAR_CONNECTION_ADMITTED) {
    name = command->action == NETWORK_SIDEBAR_CONNECTION_DISCONNECT
               ? network_sidebar_active_connection_name(
                     command->disconnect_target, "Ethernet")
               : network_sidebar_connection_name(
                     NM_CONNECTION(command->connect_profile), "Ethernet");
    notice.name = name;
  }
  notify_connection(actions, command, &notice);
  if (update->event != NETWORK_SIDEBAR_CONNECTION_ACCEPTED)
    schedule_refresh(actions, 0);
}

typedef struct {
  NetworkSidebarActions *actions;
  NetworkSidebarWiredTarget *command;
} WiredCall;

static void wired_call_replied(WiredCall *call, NMActiveConnection *accepted,
                               const GError *error) {
  network_sidebar_wired_requests_replied(call->actions->wired_requests,
                                         call->command, accepted, error);
  network_sidebar_wired_target_unref(call->command);
  network_sidebar_actions_unref(call->actions);
  g_free(call);
}

static void wired_connect_finish_cb(GObject *source, GAsyncResult *result,
                                    gpointer user_data) {
  WiredCall *call = user_data;
  g_autoptr(GError) error = NULL;
  g_autoptr(NMActiveConnection) active =
      call->command->action == NETWORK_SIDEBAR_CONNECTION_CONNECT_SAVED
          ? nm_client_activate_connection_finish(NM_CLIENT(source), result,
                                                 &error)
          : nm_client_add_and_activate_connection_finish(NM_CLIENT(source),
                                                         result, &error);
  wired_call_replied(call, active, error);
}

static void wired_disconnect_finish_cb(GObject *source, GAsyncResult *result,
                                       gpointer user_data) {
  WiredCall *call = user_data;
  g_autoptr(GError) error = NULL;
  gboolean accepted =
      nm_device_disconnect_finish(NM_DEVICE(source), result, &error);
  wired_call_replied(call, accepted ? call->command->disconnect_target : NULL,
                     error);
}

void network_sidebar_actions_toggle_wired(
    NetworkSidebarActions *owner, const NetworkSidebarWiredTarget *expected) {
  g_autoptr(NetworkSidebarActions) actions = network_sidebar_actions_ref(owner);
  NetworkSidebarWiredTarget *command = network_sidebar_wired_requests_try_begin(
      actions->wired_requests, actions->client, expected);
  if (command == NULL) {
    schedule_refresh(actions, 0);
    return;
  }

  WiredCall *call = g_new0(WiredCall, 1);
  call->actions = network_sidebar_actions_ref(actions);
  call->command = command;

  switch (command->action) {
  case NETWORK_SIDEBAR_CONNECTION_DISCONNECT: {
    /* Disconnect the device so another autoconnect profile cannot immediately
     * take its place. This leaves every saved profile's settings intact. */
    network_sidebar_activation_watch_cancel(actions->activation_watches,
                                            command->disconnect_target);
    nm_device_disconnect_async(command->device, NULL,
                               wired_disconnect_finish_cb, call);
    return;
  }

  case NETWORK_SIDEBAR_CONNECTION_CONNECT_SAVED:
    nm_client_activate_connection_async(
        actions->client, NM_CONNECTION(command->connect_profile),
        command->device, NULL, NULL, wired_connect_finish_cb, call);
    return;
  case NETWORK_SIDEBAR_CONNECTION_CREATE_AND_CONNECT:
    /* First use of a port with no suitable profile, as for `nmcli device up`.
     */
    nm_client_add_and_activate_connection_async(actions->client, NULL,
                                                command->device, NULL, NULL,
                                                wired_connect_finish_cb, call);
    return;
  case NETWORK_SIDEBAR_CONNECTION_ACTION_NONE:
    g_assert_not_reached();
  }
}

static void wifi_activation_replied(WifiActivation *wifi,
                                    NMActiveConnection *active,
                                    const GError *error,
                                    guint refresh_delay_ms) {
  if (active != NULL) {
    activation_started(wifi->async, active, on_wifi_activation_update, wifi,
                       wifi_activation_free, refresh_delay_ms);
    return;
  }
  NetworkSidebarConnectionUpdate rejected = {
      .event = NETWORK_SIDEBAR_CONNECTION_REJECTED, .error = error};
  wifi_activation_failed(wifi, error_looks_like_auth_failure(error), rejected,
                         refresh_delay_ms);
  wifi_activation_free(wifi);
}

static void activate_wifi_finish_cb(GObject *source, GAsyncResult *result,
                                    gpointer user_data) {
  g_autoptr(GError) error = NULL;
  g_autoptr(NMActiveConnection) active =
      nm_client_activate_connection_finish(NM_CLIENT(source), result, &error);
  wifi_activation_replied(user_data, active, error, 1000);
}

static void add_and_activate_wifi_finish_cb(GObject *source,
                                            GAsyncResult *result,
                                            gpointer user_data) {
  g_autoptr(GError) error = NULL;
  g_autoptr(NMActiveConnection) active =
      nm_client_add_and_activate_connection_finish(NM_CLIENT(source), result,
                                                   &error);
  wifi_activation_replied(user_data, active, error, 1200);
}

static void add_and_activate_wifi(NetworkSidebarActions *actions,
                                  NMDeviceWifi *device, NMAccessPoint *ap,
                                  const char *key_mgmt, const char *password) {
  g_autofree char *ssid = network_sidebar_ap_ssid_text(ap);
  g_autofree char *uuid = NULL;
  g_autoptr(NMConnection) connection = NULL;
  WifiActivation *wifi;

  connection = create_wifi_connection(ap, key_mgmt, password, &uuid);
  wifi = wifi_activation_new(actions, ssid, device, ap, NULL, password != NULL);
  wifi->temp_uuid = g_steal_pointer(&uuid);

  /* The profile's security limits eligible APs; NetworkManager chooses the best
   * BSSID. */
  nm_client_add_and_activate_connection_async(
      actions->client, connection, NM_DEVICE(device), NULL, NULL,
      add_and_activate_wifi_finish_cb, wifi);
}

void network_sidebar_actions_activate_saved_wifi_profile_on_device(
    NetworkSidebarActions *actions, NMRemoteConnection *connection,
    NMDeviceWifi *device, NMAccessPoint *ap) {
  g_autofree char *name =
      network_sidebar_connection_name(NM_CONNECTION(connection), "Wi-Fi");
  WifiActivation *wifi =
      wifi_activation_new(actions, name, device, ap, connection, TRUE);
  /* Profile constraints still apply while NetworkManager chooses the best
   * matching BSSID. */
  nm_client_activate_connection_async(
      actions->client, NM_CONNECTION(connection), NM_DEVICE(device), NULL, NULL,
      activate_wifi_finish_cb, wifi);
}

static NMDeviceWifi *
compatible_wifi_device_for_connection(NetworkSidebarActions *actions,
                                      NMRemoteConnection *connection) {
  const GPtrArray *devices = nm_client_get_devices(actions->client);
  NMConnection *nm_connection = NM_CONNECTION(connection);

  for (guint i = 0; devices != NULL && i < devices->len; i++) {
    NMDevice *device = g_ptr_array_index((GPtrArray *)devices, i);

    if (nm_device_get_device_type(device) != NM_DEVICE_TYPE_WIFI)
      continue;
    if (nm_device_connection_valid(device, nm_connection))
      return NM_DEVICE_WIFI(device);
  }
  return NULL;
}

void network_sidebar_actions_activate_saved_wifi_profile(
    NetworkSidebarActions *actions, NMRemoteConnection *connection) {
  g_autofree char *name =
      network_sidebar_connection_name(NM_CONNECTION(connection), "Wi-Fi");
  NMDeviceWifi *device =
      compatible_wifi_device_for_connection(actions, connection);
  WifiActivation *wifi;

  if (device == NULL) {
    g_autofree char *message = g_strdup_printf(
        "Could not connect to %s: no compatible Wi-Fi device is available",
        name);
    toast(actions, message);
    schedule_refresh(actions, 1000);
    return;
  }

  wifi = wifi_activation_new(actions, name, device, NULL, connection, TRUE);
  nm_client_activate_connection_async(
      actions->client, NM_CONNECTION(connection), NM_DEVICE(device), NULL, NULL,
      activate_wifi_finish_cb, wifi);
}

typedef struct {
  NetworkSidebarActions *actions;
  NMDeviceWifi *device;
  NMAccessPoint *ap;
} SavedWifiPasswordUpdate;

static void commit_password_finish_cb(GObject *source, GAsyncResult *result,
                                      gpointer user_data) {
  SavedWifiPasswordUpdate *data = user_data;
  NMRemoteConnection *saved = NM_REMOTE_CONNECTION(source);
  g_autoptr(GError) error = NULL;
  g_autofree char *name =
      network_sidebar_connection_name(NM_CONNECTION(saved), "Wi-Fi");

  g_autoptr(GVariant) reply =
      nm_remote_connection_update2_finish(saved, result, &error);
  if (reply == NULL) {
    g_autofree char *message =
        g_strdup_printf("Could not update Wi-Fi password for %s: %s", name,
                        error != NULL ? error->message : "unknown error");
    toast(data->actions, message);
    schedule_refresh(data->actions, 1000);
  } else if (!data->actions->stopped) {
    network_sidebar_actions_activate_saved_wifi_profile_on_device(
        data->actions, saved, data->device, data->ap);
    schedule_refresh(data->actions, 500);
  }
  network_sidebar_actions_unref(data->actions);
  g_object_unref(data->device);
  g_object_unref(data->ap);
  g_free(data);
}

static void
update_saved_wifi_password(NetworkSidebarActions *actions,
                           const NetworkSidebarWifiAuthRequest *request,
                           const char *password) {
  NMRemoteConnection *saved = request->saved;
  g_autoptr(NMConnection) clone =
      nm_simple_connection_new_clone(NM_CONNECTION(saved));
  NMSettingWirelessSecurity *security =
      nm_connection_get_setting_wireless_security(clone);
  g_autofree char *name =
      network_sidebar_connection_name(NM_CONNECTION(saved), "Wi-Fi");
  g_object_set(security, NM_SETTING_WIRELESS_SECURITY_PSK, password, NULL);
  g_autoptr(GVariant) settings = g_variant_ref_sink(
      nm_connection_to_dbus(clone, NM_CONNECTION_SERIALIZE_ALL));

  /* Let the daemon catch edits that raced with local revalidation. */
  GVariantDict options;
  g_variant_dict_init(&options, NULL);
  if (request->saved_version_id != 0)
    g_variant_dict_insert(&options, "version-id", "t",
                          request->saved_version_id);
  g_autoptr(GVariant) args = g_variant_ref_sink(g_variant_dict_end(&options));

  SavedWifiPasswordUpdate *data = g_new0(SavedWifiPasswordUpdate, 1);
  data->actions = network_sidebar_actions_ref(actions);
  data->device = g_object_ref(request->device);
  data->ap = g_object_ref(request->ap);
  g_autofree char *message =
      g_strdup_printf("Updating Wi-Fi password for %s...", name);
  nm_remote_connection_update2(saved, settings,
                               NM_SETTINGS_UPDATE2_FLAG_TO_DISK, args, NULL,
                               commit_password_finish_cb, data);
  toast(actions, message);
}

void network_sidebar_actions_submit_wifi_password(
    NetworkSidebarActions *actions,
    const NetworkSidebarWifiAuthRequest *request, const char *password) {
  if (actions->stopped)
    return;
  NetworkSidebarWifiAuthRequest current = network_sidebar_wifi_auth_request(
      request->device, request->ap, request->saved);
  if (request->kind != NETWORK_SIDEBAR_WIFI_AUTH_PASSWORD ||
      current.kind != NETWORK_SIDEBAR_WIFI_AUTH_PASSWORD ||
      g_strcmp0(request->password_key_mgmt, current.password_key_mgmt) != 0 ||
      request->saved_version_id != current.saved_version_id ||
      nm_object_get_client(NM_OBJECT(request->device)) != actions->client ||
      nm_object_get_client(NM_OBJECT(request->ap)) != actions->client ||
      (request->saved != NULL &&
       (nm_object_get_client(NM_OBJECT(request->saved)) != actions->client ||
        !network_sidebar_wifi_profile_matches(request->device, request->ap,
                                              request->saved)))) {
    toast(actions, "Wi-Fi network or profile changed; try connecting again");
    schedule_refresh(actions, 0);
    return;
  }
  const char *error = network_sidebar_wifi_password_error(password);
  if (error != NULL) {
    toast(actions, error);
    return;
  }
  if (request->saved != NULL)
    update_saved_wifi_password(actions, request, password);
  else
    add_and_activate_wifi(actions, request->device, request->ap,
                          current.password_key_mgmt, password);
}

void network_sidebar_actions_connect_wifi(NetworkSidebarActions *actions,
                                          NMDeviceWifi *device,
                                          NMAccessPoint *ap) {
  if (!ap_has_ssid(ap)) {
    g_autofree char *context = access_point_context(ap);
    g_autofree char *message =
        context != NULL ? g_strdup_printf("Opening advanced Wi-Fi editor for "
                                          "hidden network (%s); enter the SSID",
                                          context)
                        : g_strdup("Opening advanced Wi-Fi editor for hidden "
                                   "network; enter the SSID");
    toast(actions, message);
    network_sidebar_actions_create_profile(actions,
                                           NETWORK_SIDEBAR_PROFILE_WIFI);
    return;
  }

  gboolean owe = ap_supports_owe(ap);
  if (!ap_is_secure(ap) || owe) {
    add_and_activate_wifi(actions, device, ap, owe ? "owe" : NULL, NULL);
    return;
  }

  g_autofree char *ssid = network_sidebar_ap_ssid_text(ap);
  NetworkSidebarWifiAuthRequest request =
      network_sidebar_wifi_auth_request(device, ap, NULL);
  NetworkSidebarConnectionUpdate update = {
      .event = NETWORK_SIDEBAR_CONNECTION_AUTHENTICATION_REQUIRED,
      .name = ssid,
      .wifi_auth = &request};
  notify_connection(actions, NULL, &update);
}

static const char *
vpn_base_active_connection_path(NetworkSidebarActions *actions) {
  const GPtrArray *active_connections =
      nm_client_get_active_connections(actions->client);
  NMActiveConnection *fallback = NULL;
  NMActiveConnection *default6 = NULL;

  for (guint i = 0; active_connections != NULL && i < active_connections->len;
       i++) {
    NMActiveConnection *active =
        g_ptr_array_index((GPtrArray *)active_connections, i);
    const char *path = nm_object_get_path(NM_OBJECT(active));
    if (nm_active_connection_get_vpn(active) ||
        g_strcmp0(nm_active_connection_get_connection_type(active),
                  NM_SETTING_VPN_SETTING_NAME) == 0 ||
        nm_active_connection_get_state(active) !=
            NM_ACTIVE_CONNECTION_STATE_ACTIVATED ||
        path == NULL || *path == '\0')
      continue;
    if (fallback == NULL)
      fallback = active;
    if (nm_active_connection_get_default(active))
      return path;
    if (default6 == NULL && nm_active_connection_get_default6(active))
      default6 = active;
  }
  if (default6 != NULL)
    return nm_object_get_path(NM_OBJECT(default6));
  return fallback != NULL ? nm_object_get_path(NM_OBJECT(fallback)) : NULL;
}

void network_sidebar_actions_activate_vpn_connection(
    NetworkSidebarActions *actions, NMRemoteConnection *connection) {
  const char *base_path = vpn_base_active_connection_path(actions);
  g_autofree char *name =
      network_sidebar_connection_name(NM_CONNECTION(connection), "VPN");

  if (base_path == NULL) {
    toast(actions, "VPN needs an active network connection");
    schedule_refresh(actions, 500);
    return;
  }

  AsyncAction *async = async_action_new(actions, name);
  connection_admitted(async, NETWORK_SIDEBAR_CONNECTION_CONNECT_SAVED);
  nm_client_activate_connection_async(
      actions->client, NM_CONNECTION(connection), NULL, base_path, NULL,
      activate_finish_cb, async);
}

void network_sidebar_actions_activate_wireguard_connection(
    NetworkSidebarActions *actions, NMRemoteConnection *connection) {
  if (!nm_client_networking_get_enabled(actions->client)) {
    toast(actions, "Enable networking to connect WireGuard");
    schedule_refresh(actions, 500);
    return;
  }

  /* WireGuard is a native virtual device, not a VPN plugin on a base
   * connection. */
  network_sidebar_actions_activate_connection(
      actions, NM_CONNECTION(connection), NULL, NULL);
}

static void deactivate_finish_cb(GObject *source, GAsyncResult *result,
                                 gpointer user_data) {
  AsyncAction *async = user_data;
  g_autoptr(GError) error = NULL;

  gboolean disconnected =
      nm_client_deactivate_connection_finish(NM_CLIENT(source), result, &error);
  NetworkSidebarConnectionUpdate update = {
      .event = disconnected ? NETWORK_SIDEBAR_CONNECTION_SUCCEEDED
                            : NETWORK_SIDEBAR_CONNECTION_REJECTED,
      .error = error};
  notify_connection(async->actions, async, &update);
  schedule_refresh(async->actions, 700);
  async_action_free(async);
}

void network_sidebar_actions_deactivate(NetworkSidebarActions *actions,
                                        NMActiveConnection *active) {
  g_autofree char *name =
      network_sidebar_active_connection_name(active, "connection");
  AsyncAction *async = async_action_new(actions, name);

  network_sidebar_activation_watch_cancel(actions->activation_watches, active);
  connection_admitted(async, NETWORK_SIDEBAR_CONNECTION_DISCONNECT);
  nm_client_deactivate_connection_async(actions->client, active, NULL,
                                        deactivate_finish_cb, async);
}

static void delete_finish_cb(GObject *source, GAsyncResult *result,
                             gpointer user_data) {
  AsyncAction *async = user_data;
  g_autoptr(GError) error = NULL;

  if (!nm_remote_connection_delete_finish(NM_REMOTE_CONNECTION(source), result,
                                          &error)) {
    g_autofree char *message =
        g_strdup_printf("Could not remove %s: %s", async->name,
                        error != NULL ? error->message : "unknown error");
    toast(async->actions, message);
  } else {
    g_autofree char *message = g_strdup_printf("Removed %s", async->name);
    toast(async->actions, message);
  }
  schedule_refresh(async->actions, 700);
  async_action_free(async);
}

typedef struct {
  AsyncAction *async;
  NMRemoteConnection *connection;
} DeleteAfterDeactivate;

static void delete_after_deactivate_finish_cb(GObject *source,
                                              GAsyncResult *result,
                                              gpointer user_data) {
  g_autofree DeleteAfterDeactivate *pending = user_data;
  AsyncAction *async = pending->async;
  g_autoptr(NMRemoteConnection) connection = pending->connection;
  g_autoptr(GError) error = NULL;

  if (!nm_client_deactivate_connection_finish(NM_CLIENT(source), result,
                                              &error)) {
    g_autofree char *message = g_strdup_printf(
        "Could not disconnect %s before removing it: %s", async->name,
        error != NULL ? error->message : "unknown error");
    toast(async->actions, message);
    schedule_refresh(async->actions, 700);
    async_action_free(async);
    return;
  }

  {
    g_autofree char *message = g_strdup_printf("Removing %s...", async->name);
    toast(async->actions, message);
  }
  nm_remote_connection_delete_async(connection, NULL, delete_finish_cb, async);
}

void network_sidebar_actions_delete_connection(NetworkSidebarActions *actions,
                                               NMRemoteConnection *connection) {
  if (actions->stopped)
    return;
  if (nm_object_get_client(NM_OBJECT(connection)) != actions->client) {
    toast(actions, "The profile is no longer available");
    schedule_refresh(actions, 0);
    return;
  }
  g_autofree char *name =
      network_sidebar_connection_name(NM_CONNECTION(connection), "connection");
  NMActiveConnection *active = network_sidebar_active_connection_by_uuid(
      actions->client, nm_connection_get_uuid(NM_CONNECTION(connection)));

  if (active != NULL) {
    DeleteAfterDeactivate *pending = g_new0(DeleteAfterDeactivate, 1);
    g_autofree char *message =
        g_strdup_printf("Disconnecting and removing %s...", name);

    pending->async = async_action_new(actions, name);
    pending->connection = g_object_ref(connection);
    network_sidebar_activation_watch_cancel(actions->activation_watches,
                                            active);
    toast(actions, message);
    nm_client_deactivate_connection_async(actions->client, active, NULL,
                                          delete_after_deactivate_finish_cb,
                                          pending);
    return;
  }

  {
    g_autofree char *message = g_strdup_printf("Removing %s...", name);
    toast(actions, message);
  }
  nm_remote_connection_delete_async(connection, NULL, delete_finish_cb,
                                    async_action_new(actions, name));
}

static gboolean open_editor(NetworkSidebarActions *actions,
                            const char *const *args) {
  g_autoptr(NetworkSidebarActions) keep_alive =
      network_sidebar_actions_ref(actions);

  if (actions->request_editor == NULL)
    return FALSE;
  actions->request_editor(args, actions->user_data);
  return TRUE;
}

gboolean
network_sidebar_actions_edit_connection(NetworkSidebarActions *actions,
                                        NMRemoteConnection *connection) {
  const char *uuid = nm_connection_get_uuid(NM_CONNECTION(connection));
  if (uuid == NULL || *uuid == '\0')
    return open_editor(actions, NULL);
  g_autofree char *edit_arg = g_strdup_printf("--edit=%s", uuid);
  return open_editor(actions, (const char *const[]){edit_arg, NULL});
}

gboolean
network_sidebar_actions_create_profile(NetworkSidebarActions *actions,
                                       NetworkSidebarProfileKind kind) {
  const char *type_arg;

  switch (kind) {
  case NETWORK_SIDEBAR_PROFILE_WIFI:
    type_arg = "--type=802-11-wireless";
    break;
  case NETWORK_SIDEBAR_PROFILE_VPN:
    type_arg = "--type=vpn";
    break;
  case NETWORK_SIDEBAR_PROFILE_WIREGUARD:
    type_arg = "--type=wireguard";
    break;
  default:
    g_return_val_if_reached(FALSE);
  }
  return open_editor(actions,
                     (const char *const[]){"--create", type_arg, NULL});
}
