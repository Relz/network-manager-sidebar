#include "gui/wifi_auth_presenter.h"

#include "data/labels.h"
#include "data/wifi_auth.h"
#include "gui/dialog.h"

struct _NetworkSidebarWifiAuthPresenter {
  NetworkSidebarActions *actions;
  NetworkSidebarWifiAuthMessageCallback message;
  gpointer user_data;
  GWeakRef parent;
  GCancellable *lifetime;
};

typedef struct {
  NetworkSidebarWifiAuthPresenter *presenter;
  NetworkSidebarWifiAuthRequest request;
  AdwAlertDialog *dialog;
  GtkWidget *password_row;
} PasswordDialog;

static void presenter_clear(gpointer data) {
  NetworkSidebarWifiAuthPresenter *presenter = data;
  network_sidebar_actions_unref(presenter->actions);
  g_weak_ref_clear(&presenter->parent);
  g_object_unref(presenter->lifetime);
}

static void presenter_unref(NetworkSidebarWifiAuthPresenter *presenter) {
  g_rc_box_release_full(presenter, presenter_clear);
}

G_DEFINE_AUTOPTR_CLEANUP_FUNC(NetworkSidebarWifiAuthPresenter, presenter_unref)

static void password_dialog_free(gpointer user_data) {
  PasswordDialog *data = user_data;
  presenter_unref(data->presenter);
  g_object_unref(data->request.device);
  g_object_unref(data->request.ap);
  g_clear_object(&data->request.saved);
  g_free(data);
}

static GtkWidget *find_connect_button(GtkWidget *widget) {
  if (GTK_IS_BUTTON(widget) &&
      g_strcmp0(gtk_button_get_label(GTK_BUTTON(widget)), "Connect") == 0)
    return widget;
  if (GTK_IS_LABEL(widget) &&
      g_strcmp0(gtk_label_get_text(GTK_LABEL(widget)), "Connect") == 0)
    return gtk_widget_get_ancestor(widget, GTK_TYPE_BUTTON);
  for (GtkWidget *child = gtk_widget_get_first_child(widget); child != NULL;
       child = gtk_widget_get_next_sibling(child)) {
    GtkWidget *button = find_connect_button(child);
    if (button != NULL)
      return button;
  }
  return NULL;
}

static void sync_password_response(PasswordDialog *data) {
  const char *password =
      gtk_editable_get_text(GTK_EDITABLE(data->password_row));
  gboolean enabled = network_sidebar_wifi_password_error(password) == NULL;
  adw_alert_dialog_set_response_enabled(data->dialog, "connect", enabled);
  GtkWidget *button = find_connect_button(GTK_WIDGET(data->dialog));
  if (button != NULL)
    gtk_widget_set_tooltip_text(
        button,
        enabled ? NULL : NETWORK_SIDEBAR_WIFI_PASSWORD_TOO_SHORT_MESSAGE);
}

static gboolean on_query_tooltip(GtkWidget *widget, int x, int y,
                                 gboolean keyboard_mode, GtkTooltip *tooltip,
                                 gpointer user_data) {
  PasswordDialog *data = user_data;
  if (keyboard_mode ||
      adw_alert_dialog_get_response_enabled(data->dialog, "connect"))
    return FALSE;
  GtkWidget *picked = gtk_widget_pick(widget, x, y, GTK_PICK_INSENSITIVE);
  GtkWidget *button =
      picked != NULL ? gtk_widget_get_ancestor(picked, GTK_TYPE_BUTTON) : NULL;
  if (button == NULL || button != find_connect_button(widget))
    return FALSE;
  gtk_tooltip_set_text(tooltip,
                       NETWORK_SIDEBAR_WIFI_PASSWORD_TOO_SHORT_MESSAGE);
  return TRUE;
}

static void password_chosen_cb(GObject *source, GAsyncResult *result,
                               gpointer user_data) {
  PasswordDialog *data = user_data;
  NetworkSidebarWifiAuthPresenter *presenter = data->presenter;
  const char *response =
      adw_alert_dialog_choose_finish(ADW_ALERT_DIALOG(source), result);
  if (g_cancellable_is_cancelled(presenter->lifetime) ||
      g_strcmp0(response, "connect") != 0)
    return;
  const char *password =
      gtk_editable_get_text(GTK_EDITABLE(data->password_row));
  network_sidebar_actions_submit_wifi_password(presenter->actions,
                                               &data->request, password);
}

static void prompt_password(NetworkSidebarWifiAuthPresenter *presenter,
                            GtkWidget *parent,
                            const NetworkSidebarWifiAuthRequest *request) {
  g_autofree char *ssid = network_sidebar_ap_ssid_text(request->ap);
  g_autofree char *heading = g_strdup_printf("Connect to %s", ssid);
  g_autofree char *body = g_strdup_printf(
      "Enter the Wi-Fi password. It must be at least %d characters.",
      NETWORK_SIDEBAR_WIFI_PASSWORD_MIN_LENGTH);
  AdwAlertDialog *dialog =
      ADW_ALERT_DIALOG(adw_alert_dialog_new(heading, body));
  gtk_widget_add_css_class(GTK_WIDGET(dialog), "nm-sidebar-dialog");
  adw_alert_dialog_add_response(dialog, "cancel", "Cancel");
  adw_alert_dialog_add_response(dialog, "connect", "Connect");
  adw_alert_dialog_set_default_response(dialog, "connect");
  adw_alert_dialog_set_close_response(dialog, "cancel");
  adw_alert_dialog_set_response_appearance(dialog, "connect",
                                           ADW_RESPONSE_SUGGESTED);

  GtkWidget *list = gtk_list_box_new();
  gtk_widget_add_css_class(list, "boxed-list");
  gtk_list_box_set_selection_mode(GTK_LIST_BOX(list), GTK_SELECTION_NONE);
  GtkWidget *password_row = adw_password_entry_row_new();
  adw_preferences_row_set_title(ADW_PREFERENCES_ROW(password_row), "Password");
  adw_entry_row_set_activates_default(ADW_ENTRY_ROW(password_row), TRUE);
  gtk_list_box_append(GTK_LIST_BOX(list), password_row);
  adw_alert_dialog_set_extra_child(dialog, list);

  PasswordDialog *data = g_new0(PasswordDialog, 1);
  data->presenter = g_rc_box_acquire(presenter);
  data->request = *request;
  g_object_ref(data->request.device);
  g_object_ref(data->request.ap);
  if (data->request.saved != NULL)
    g_object_ref(data->request.saved);
  data->dialog = dialog;
  data->password_row = password_row;
  g_object_set_data_full(G_OBJECT(dialog), "nm-sidebar-wifi-password", data,
                         password_dialog_free);
  g_signal_connect_swapped(password_row, "notify::text",
                           G_CALLBACK(sync_password_response), data);
  g_signal_connect_swapped(dialog, "map", G_CALLBACK(sync_password_response),
                           data);
  gtk_widget_set_has_tooltip(GTK_WIDGET(dialog), TRUE);
  g_signal_connect(dialog, "query-tooltip", G_CALLBACK(on_query_tooltip), data);
  sync_password_response(data);
  network_sidebar_dialog_close_on_backdrop_click(ADW_DIALOG(dialog));
  adw_alert_dialog_choose(dialog, parent, presenter->lifetime,
                          password_chosen_cb, data);
}

gboolean network_sidebar_wifi_auth_presenter_present(
    NetworkSidebarWifiAuthPresenter *owner,
    const NetworkSidebarConnectionUpdate *update) {
  /* Posting a message can synchronously tear down the presenter. */
  g_autoptr(NetworkSidebarWifiAuthPresenter) presenter =
      g_rc_box_acquire(owner);
  g_autoptr(GObject) parent = g_weak_ref_get(&presenter->parent);
  if (parent == NULL || g_cancellable_is_cancelled(presenter->lifetime))
    return FALSE;

  const NetworkSidebarWifiAuthRequest *request = update->wifi_auth;
  g_autofree char *message = NULL;
  if (request->ap == NULL)
    message = g_strdup_printf("Wi-Fi password needed for %s; opening editor",
                              update->name);
  else if (request->kind != NETWORK_SIDEBAR_WIFI_AUTH_PASSWORD)
    message =
        g_strdup_printf("Opening advanced Wi-Fi editor for %s", update->name);
  else if (update->event != NETWORK_SIDEBAR_CONNECTION_AUTHENTICATION_REQUIRED)
    message = g_strdup_printf("Wi-Fi password needed for %s", update->name);

  if (message != NULL)
    presenter->message(message, presenter->user_data);
  if (g_cancellable_is_cancelled(presenter->lifetime))
    return FALSE;
  switch (request->kind) {
  case NETWORK_SIDEBAR_WIFI_AUTH_PASSWORD:
    prompt_password(presenter, GTK_WIDGET(parent), request);
    return TRUE;
  case NETWORK_SIDEBAR_WIFI_AUTH_EDIT_PROFILE:
    return network_sidebar_actions_edit_connection(presenter->actions,
                                                   request->saved);
  case NETWORK_SIDEBAR_WIFI_AUTH_CREATE_PROFILE:
    return network_sidebar_actions_create_profile(presenter->actions,
                                                  NETWORK_SIDEBAR_PROFILE_WIFI);
  }
  return FALSE;
}

NetworkSidebarWifiAuthPresenter *network_sidebar_wifi_auth_presenter_new(
    NetworkSidebarActions *actions,
    NetworkSidebarWifiAuthMessageCallback message, gpointer user_data) {
  NetworkSidebarWifiAuthPresenter *presenter =
      g_rc_box_new0(NetworkSidebarWifiAuthPresenter);
  presenter->actions = network_sidebar_actions_ref(actions);
  presenter->message = message;
  presenter->user_data = user_data;
  g_weak_ref_init(&presenter->parent, NULL);
  presenter->lifetime = g_cancellable_new();
  return presenter;
}

void network_sidebar_wifi_auth_presenter_set_parent(
    NetworkSidebarWifiAuthPresenter *presenter, GtkWindow *parent) {
  g_weak_ref_set(&presenter->parent, parent);
}

void network_sidebar_wifi_auth_presenter_free(
    NetworkSidebarWifiAuthPresenter *presenter) {
  g_cancellable_cancel(presenter->lifetime);
  presenter_unref(presenter);
}
