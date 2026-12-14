#ifndef NETWORK_SIDEBAR_ACTIONS_NETWORK_ACTIONS_H
#define NETWORK_SIDEBAR_ACTIONS_NETWORK_ACTIONS_H

#include "actions/connection_event.h"
#include "data/wired.h"

G_BEGIN_DECLS

typedef struct _NetworkSidebarActions NetworkSidebarActions;

typedef enum {
  NETWORK_SIDEBAR_PROFILE_WIFI,
  NETWORK_SIDEBAR_PROFILE_VPN,
  NETWORK_SIDEBAR_PROFILE_WIREGUARD,
} NetworkSidebarProfileKind;

typedef void (*NetworkSidebarMessageCallback)(const char *message,
                                              gpointer user_data);
typedef void (*NetworkSidebarScheduleRefreshCallback)(guint delay_ms,
                                                      gpointer user_data);
typedef void (*NetworkSidebarRequestEditorCallback)(const char *const *args,
                                                    gpointer user_data);

NetworkSidebarActions *network_sidebar_actions_new(
    NMClient *client, NetworkSidebarMessageCallback message,
    NetworkSidebarScheduleRefreshCallback schedule_refresh,
    NetworkSidebarRequestEditorCallback request_editor, gpointer user_data);
NetworkSidebarActions *
network_sidebar_actions_ref(NetworkSidebarActions *actions);
void network_sidebar_actions_unref(NetworkSidebarActions *actions);
/* Detach GUI callbacks and cancel activation watches before GUI teardown. */
void network_sidebar_actions_stop(NetworkSidebarActions *actions);
/* Observer data is borrowed; detach the observer before freeing it. */
void network_sidebar_actions_set_connection_notify(
    NetworkSidebarActions *actions, NetworkSidebarConnectionNotify notify,
    gpointer user_data);

gboolean network_sidebar_actions_get_wifi_scan_in_progress(
    NetworkSidebarActions *actions);
const char *
network_sidebar_actions_get_wifi_scan_error(NetworkSidebarActions *actions);
void network_sidebar_actions_set_networking_enabled(
    NetworkSidebarActions *actions, gboolean enabled);
void network_sidebar_actions_set_wireless_enabled(
    NetworkSidebarActions *actions, gboolean enabled);
void network_sidebar_actions_request_scan(NetworkSidebarActions *actions);
void network_sidebar_actions_schedule_refresh(NetworkSidebarActions *actions,
                                              guint delay_ms);
NetworkSidebarWiredPort
network_sidebar_actions_get_wired_port(NetworkSidebarActions *actions,
                                       NMDevice *device);
void network_sidebar_actions_toggle_wired(
    NetworkSidebarActions *actions, const NetworkSidebarWiredTarget *expected);
void network_sidebar_actions_activate_connection(NetworkSidebarActions *actions,
                                                 NMConnection *connection,
                                                 NMDevice *device,
                                                 const char *specific_object);
void network_sidebar_actions_connect_wifi(NetworkSidebarActions *actions,
                                          NMDeviceWifi *device,
                                          NMAccessPoint *ap);
/* Revalidate the password request against the current AP and profile. */
void network_sidebar_actions_submit_wifi_password(
    NetworkSidebarActions *actions,
    const NetworkSidebarWifiAuthRequest *request, const char *password);
void network_sidebar_actions_activate_saved_wifi_profile(
    NetworkSidebarActions *actions, NMRemoteConnection *connection);
void network_sidebar_actions_activate_saved_wifi_profile_on_device(
    NetworkSidebarActions *actions, NMRemoteConnection *connection,
    NMDeviceWifi *device, NMAccessPoint *ap);
void network_sidebar_actions_activate_vpn_connection(
    NetworkSidebarActions *actions, NMRemoteConnection *connection);
void network_sidebar_actions_activate_wireguard_connection(
    NetworkSidebarActions *actions, NMRemoteConnection *connection);
void network_sidebar_actions_deactivate(NetworkSidebarActions *actions,
                                        NMActiveConnection *active);
void network_sidebar_actions_delete_connection(NetworkSidebarActions *actions,
                                               NMRemoteConnection *connection);
/* TRUE if the request was handed to the profile-editor presenter. */
gboolean
network_sidebar_actions_edit_connection(NetworkSidebarActions *actions,
                                        NMRemoteConnection *connection);
gboolean network_sidebar_actions_create_profile(NetworkSidebarActions *actions,
                                                NetworkSidebarProfileKind kind);

G_DEFINE_AUTOPTR_CLEANUP_FUNC(NetworkSidebarActions,
                              network_sidebar_actions_unref)

G_END_DECLS

#endif
