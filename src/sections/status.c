#include "sections/status.h"

#include "data/connection_state.h"
#include "data/labels.h"
#include "sections/helpers.h"

typedef struct {
  NetworkSidebarActions *actions;
  NetworkSidebarWiredTarget *target;
} WiredRowAction;

static void wired_row_action_free(gpointer user_data, GClosure *closure) {
  WiredRowAction *data = user_data;
  (void)closure;
  network_sidebar_wired_target_unref(data->target);
  network_sidebar_actions_unref(data->actions);
  g_free(data);
}

static void on_wired_row_activated(GtkListBoxRow *row, gpointer user_data) {
  WiredRowAction *data = user_data;
  gtk_list_box_row_set_activatable(row, FALSE);
  network_sidebar_actions_toggle_wired(data->actions, data->target);
}

static GtkWidget *wired_row(NetworkSidebarActions *actions,
                            const NetworkSidebarWiredPort *port) {
  g_autofree char *iface = network_sidebar_display_text(
      nm_device_get_iface(port->target.device), "Ethernet");
  g_autofree char *title =
      port->active != NULL
          ? network_sidebar_active_connection_name(port->active, "Ethernet")
          : network_sidebar_connection_name(
                NM_CONNECTION(port->display_profile), "Ethernet");
  g_autofree char *subtitle = NULL;
  const char *status = NULL;
  NetworkSidebarWiredState displayed = port->state;
  NetworkSidebarRowState style = NETWORK_SIDEBAR_ROW_STATE_NONE;
  GtkWidget *row;

  if (displayed != NETWORK_SIDEBAR_WIRED_UNAVAILABLE &&
      port->pending_action != NETWORK_SIDEBAR_CONNECTION_ACTION_NONE) {
    displayed = port->pending_action == NETWORK_SIDEBAR_CONNECTION_DISCONNECT
                    ? NETWORK_SIDEBAR_WIRED_DISCONNECTING
                    : NETWORK_SIDEBAR_WIRED_CONNECTING;
  }
  switch (displayed) {
  case NETWORK_SIDEBAR_WIRED_CONNECTED:
    style = NETWORK_SIDEBAR_ROW_STATE_ACTIVE;
    break;
  case NETWORK_SIDEBAR_WIRED_DISCONNECTED:
    if (port->profile_busy)
      status = "Disconnected (profile in use)";
    style = NETWORK_SIDEBAR_ROW_STATE_DISCONNECTED;
    break;
  case NETWORK_SIDEBAR_WIRED_CONNECTING:
    status = "Connecting…";
    style = NETWORK_SIDEBAR_ROW_STATE_CONNECTING;
    break;
  case NETWORK_SIDEBAR_WIRED_DISCONNECTING:
    status = "Disconnecting…";
    break;
  default:
    status = "Unavailable";
    break;
  }

  subtitle = status != NULL ? g_strdup_printf("%s - %s", iface, status)
                            : g_steal_pointer(&iface);
  row = network_sidebar_action_row(title, subtitle, "network-wired-symbolic");
  adw_preferences_row_set_use_markup(ADW_PREFERENCES_ROW(row), FALSE);
  network_sidebar_apply_row_state(row, style);
  gtk_list_box_row_set_activatable(GTK_LIST_BOX_ROW(row),
                                   port->target.action !=
                                       NETWORK_SIDEBAR_CONNECTION_ACTION_NONE);
  if (port->target.action != NETWORK_SIDEBAR_CONNECTION_ACTION_NONE) {
    WiredRowAction *data = g_new0(WiredRowAction, 1);
    data->actions = network_sidebar_actions_ref(actions);
    data->target = network_sidebar_wired_target_dup(&port->target);
    gtk_widget_set_tooltip_text(
        row, port->target.action == NETWORK_SIDEBAR_CONNECTION_DISCONNECT
                 ? "Disconnect"
                 : "Connect");
    g_signal_connect_data(row, "activated", G_CALLBACK(on_wired_row_activated),
                          data, wired_row_action_free, 0);
  }
  return row;
}

void network_sidebar_add_status_group(GtkBox *content, NMClient *client,
                                      NetworkSidebarActions *actions) {
  GtkWidget *group = NULL;
  const GPtrArray *devices = nm_client_get_devices(client);

  for (guint i = 0; devices != NULL && i < devices->len; i++) {
    NMDevice *device = g_ptr_array_index(devices, i);
    NetworkSidebarWiredPort port =
        network_sidebar_actions_get_wired_port(actions, device);
    if (port.state == NETWORK_SIDEBAR_WIRED_NOT_ETHERNET ||
        port.state == NETWORK_SIDEBAR_WIRED_NO_CARRIER)
      continue;
    if (group == NULL)
      group = network_sidebar_section_group("Wired");
    adw_preferences_group_add(ADW_PREFERENCES_GROUP(group),
                              wired_row(actions, &port));
  }

  if (group != NULL)
    gtk_box_append(content, group);
}
