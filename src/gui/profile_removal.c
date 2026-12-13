#include "gui/profile_removal.h"

#include "data/connection_state.h"
#include "data/labels.h"
#include "gui/dialog.h"

typedef struct {
  NetworkSidebarActions *actions;
  NMRemoteConnection *connection;
} RemovalConfirmation;

static void removal_chosen_cb(GObject *source, GAsyncResult *result,
                              gpointer user_data) {
  RemovalConfirmation *confirmation = user_data;
  const char *response =
      adw_alert_dialog_choose_finish(ADW_ALERT_DIALOG(source), result);
  if (g_strcmp0(response, "confirm") == 0)
    network_sidebar_actions_delete_connection(confirmation->actions,
                                              confirmation->connection);
  network_sidebar_actions_unref(confirmation->actions);
  g_object_unref(confirmation->connection);
  g_free(confirmation);
}

void network_sidebar_present_profile_removal(GtkWidget *parent,
                                             NetworkSidebarActions *actions,
                                             NMRemoteConnection *connection,
                                             const char *profile_kind) {
  NMClient *client = nm_object_get_client(NM_OBJECT(connection));
  if (client == NULL || gtk_widget_get_root(parent) == NULL)
    return;

  const char *uuid = nm_connection_get_uuid(NM_CONNECTION(connection));
  gboolean active =
      network_sidebar_active_connection_by_uuid(client, uuid) != NULL;
  g_autofree char *name =
      network_sidebar_connection_name(NM_CONNECTION(connection), profile_kind);
  g_autofree char *heading = g_strdup_printf("Remove %s?", name);
  g_autofree char *body =
      active ? g_strdup_printf("This disconnects the active %s connection and "
                               "removes the saved profile from NetworkManager.",
                               profile_kind)
             : g_strdup_printf(
                   "This removes the saved %s profile from NetworkManager.",
                   profile_kind);

  AdwAlertDialog *dialog =
      ADW_ALERT_DIALOG(adw_alert_dialog_new(heading, body));
  gtk_widget_add_css_class(GTK_WIDGET(dialog), "nm-sidebar-dialog");
  adw_alert_dialog_add_response(dialog, "cancel", "Cancel");
  adw_alert_dialog_add_response(dialog, "confirm", "Remove");
  adw_alert_dialog_set_close_response(dialog, "cancel");
  adw_alert_dialog_set_default_response(dialog, "cancel");
  adw_alert_dialog_set_response_appearance(dialog, "confirm",
                                           ADW_RESPONSE_DESTRUCTIVE);
  network_sidebar_dialog_close_on_backdrop_click(ADW_DIALOG(dialog));

  RemovalConfirmation *confirmation = g_new0(RemovalConfirmation, 1);
  confirmation->actions = network_sidebar_actions_ref(actions);
  confirmation->connection = g_object_ref(connection);
  adw_alert_dialog_choose(dialog, parent, NULL, removal_chosen_cb,
                          confirmation);
}
