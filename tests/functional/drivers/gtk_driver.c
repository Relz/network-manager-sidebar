/* Uninstalled GTK driver. Only the parent test has the request/reply pipes.
 * Observe the mapped widgets, including states represented solely by CSS. */
#include "actions/network_actions.h"
#include "amneziawg/link_identity.h"
#include "awg_link.h"

#include <NetworkManager.h>
#include <adwaita.h>
#include <glib-unix.h>
#include <polkit/polkit.h>
#include <stdio.h>

static GPtrArray *widgets;
static GPtrArray *events;

/* The first clock read in request_scan is the throttle timestamp. Keep all
 * other reads, including IPC deadlines and worker threads, on real time. */
static _Thread_local struct {
  gboolean sampling;
  gboolean manual;
  gint64 now_us;
} scan_clock;

gint64 __real_g_get_monotonic_time(void);
gint64 __wrap_g_get_monotonic_time(void) {
  if (!scan_clock.sampling)
    return __real_g_get_monotonic_time();
  scan_clock.sampling = FALSE;
  if (!scan_clock.manual)
    scan_clock.now_us = __real_g_get_monotonic_time();
  return scan_clock.now_us;
}

void __real_network_sidebar_actions_request_scan(NetworkSidebarActions *);
void __wrap_network_sidebar_actions_request_scan(
    NetworkSidebarActions *actions) {
  scan_clock.sampling = TRUE;
  __real_network_sidebar_actions_request_scan(actions);
  scan_clock.sampling = FALSE;
}

/* Provide deterministic plugin metadata regardless of the host installation. */
GSList *__wrap_nm_vpn_plugin_info_list_load(void) {
  g_autoptr(GKeyFile) plugin = g_key_file_new();
  if (g_getenv("BDD_NO_PLUGIN"))
    return NULL;
  g_key_file_set_string(plugin, "VPN Connection", "name", "Test VPN");
  g_key_file_set_string(plugin, "VPN Connection", "service",
                        "org.freedesktop.NetworkManager.test");
  NMVpnPluginInfo *info = nm_vpn_plugin_info_new_with_data(NULL, plugin, NULL);
  g_assert_nonnull(info);
  return g_slist_prepend(NULL, info);
}

gboolean __wrap_network_sidebar_amneziawg_link_snapshot_observe(
    const NetworkSidebarAmneziaWGLinkSnapshot *snapshot, const char *name,
    const char *token, NetworkSidebarAmneziaWGLinkObservation *observation) {
  (void)snapshot;
  observe_link(g_get_home_dir(), name, token, observation);
  return TRUE;
}

/* The unauthorized section is hidden both before and after the check.
 * Observe the reply so its initial absence cannot satisfy the test. */
PolkitAuthorizationResult *
__real_polkit_authority_check_authorization_finish(PolkitAuthority *,
                                                   GAsyncResult *, GError **);
PolkitAuthorizationResult *__wrap_polkit_authority_check_authorization_finish(
    PolkitAuthority *authority, GAsyncResult *result, GError **error) {
  PolkitAuthorizationResult *reply =
      __real_polkit_authority_check_authorization_finish(authority, result,
                                                         error);
  if (reply && !polkit_authorization_result_get_is_authorized(reply))
    g_ptr_array_add(events, g_strdup("authorization denied"));
  return reply;
}

/* Record even short-lived dialogs and successes between observations. */
void __real_adw_alert_dialog_choose(AdwAlertDialog *, GtkWidget *,
                                    GCancellable *, GAsyncReadyCallback,
                                    gpointer);
void __wrap_adw_alert_dialog_choose(AdwAlertDialog *dialog, GtkWidget *parent,
                                    GCancellable *cancellable,
                                    GAsyncReadyCallback callback,
                                    gpointer data) {
  g_ptr_array_add(
      events,
      g_strdup_printf("dialog: %s", adw_alert_dialog_get_heading(dialog)));
  __real_adw_alert_dialog_choose(dialog, parent, cancellable, callback, data);
}

void __real_adw_toast_overlay_add_toast(AdwToastOverlay *, AdwToast *);
void __wrap_adw_toast_overlay_add_toast(AdwToastOverlay *overlay,
                                        AdwToast *toast) {
  g_ptr_array_add(events, g_strdup(adw_toast_get_title(toast)));
  __real_adw_toast_overlay_add_toast(overlay, toast);
}

void __real_gtk_widget_add_css_class(GtkWidget *, const char *);
void __wrap_gtk_widget_add_css_class(GtkWidget *widget, const char *css) {
  if (ADW_IS_ACTION_ROW(widget) && g_str_equal(css, "active-connection-row"))
    g_ptr_array_add(events, g_strdup_printf("active: %s",
                                            adw_preferences_row_get_title(
                                                ADW_PREFERENCES_ROW(widget))));
  __real_gtk_widget_add_css_class(widget, css);
}

static const char *row_state(GtkWidget *widget) {
  if (gtk_widget_has_css_class(widget, "active-connection-row"))
    return "active";
  if (gtk_widget_has_css_class(widget, "connecting-connection-row"))
    return "connecting";
  if (gtk_widget_has_css_class(widget, "failed-connection-row"))
    return "failed";
  if (gtk_widget_has_css_class(widget, "disconnected-connection-row"))
    return "disconnected";
  return "inactive";
}

static void describe(GtkWidget *widget, const char *role, const char *name,
                     const char *parent, const char *detail, const char *state,
                     gboolean enabled) {
  const char *tooltip = gtk_widget_get_tooltip_text(widget);
  const char *fields[] = {role, name, parent, detail, tooltip, state};
  for (guint i = 0; i < G_N_ELEMENTS(fields); i++) {
    g_autofree char *value = g_strdup(fields[i] ? fields[i] : "");
    printf("%s\t", g_strdelimit(value, "\r\n\t", ' '));
  }
  printf("%d\n", enabled && gtk_widget_is_sensitive(widget));
  g_ptr_array_add(widgets, g_object_ref(widget));
}

static void inspect(GtkWidget *widget, const char *parent) {
  if (!gtk_widget_get_mapped(widget))
    return;
  const char *tooltip = gtk_widget_get_tooltip_text(widget);
  if (ADW_IS_PREFERENCES_GROUP(widget)) {
    parent = adw_preferences_group_get_title(ADW_PREFERENCES_GROUP(widget));
  } else if (ADW_IS_ACTION_ROW(widget)) {
    const char *title =
        adw_preferences_row_get_title(ADW_PREFERENCES_ROW(widget));
    describe(widget, "row", title, parent,
             adw_action_row_get_subtitle(ADW_ACTION_ROW(widget)),
             row_state(widget),
             gtk_list_box_row_get_activatable(GTK_LIST_BOX_ROW(widget)));
    parent = title;
  } else if (GTK_IS_SWITCH(widget)) {
    describe(widget, "switch", tooltip ? tooltip : "Wi-Fi", parent, NULL,
             gtk_switch_get_active(GTK_SWITCH(widget)) ? "enabled" : "disabled",
             TRUE);
  } else if (ADW_IS_ALERT_DIALOG(widget)) {
    AdwAlertDialog *dialog = ADW_ALERT_DIALOG(widget);
    parent = adw_alert_dialog_get_heading(dialog);
    describe(widget, "dialog", parent, NULL, adw_alert_dialog_get_body(dialog),
             NULL, TRUE);
  } else if (ADW_IS_PASSWORD_ENTRY_ROW(widget)) {
    describe(widget, "password", "Password", parent, NULL, NULL, TRUE);
  } else if (GTK_IS_MENU_BUTTON(widget)) {
    describe(widget, "menu", tooltip, parent, NULL, NULL, TRUE);
  } else if (GTK_IS_BUTTON(widget)) {
    const char *label = gtk_button_get_label(GTK_BUTTON(widget));
    describe(widget, "button", label ? label : tooltip, parent, NULL, NULL,
             TRUE);
  } else if (GTK_IS_LABEL(widget)) {
    describe(widget, "label", gtk_label_get_text(GTK_LABEL(widget)), parent,
             NULL, NULL, TRUE);
  } else if (GTK_IS_FILE_CHOOSER(widget) && GTK_IS_DIALOG(widget)) {
    g_autoptr(GFile) file = gtk_file_chooser_get_file(GTK_FILE_CHOOSER(widget));
    g_autofree char *path = file ? g_file_get_path(file) : NULL;
    describe(widget, "chooser", gtk_window_get_title(GTK_WINDOW(widget)), NULL,
             path, NULL, TRUE);
    return;
  }
  for (GtkWidget *child = gtk_widget_get_first_child(widget); child;
       child = gtk_widget_get_next_sibling(child))
    inspect(child, parent);
}

static gboolean act(GtkWidget *widget, const char *value) {
  if (!gtk_widget_get_mapped(widget) || !gtk_widget_is_sensitive(widget))
    return FALSE;
  if (GTK_IS_FILE_CHOOSER(widget)) {
    if (*value == '/') {
      g_autoptr(GFile) file = g_file_new_for_path(value);
      return gtk_file_chooser_set_file(GTK_FILE_CHOOSER(widget), file, NULL);
    }
    gtk_dialog_response(GTK_DIALOG(widget), g_str_equal(value, "cancel")
                                                ? GTK_RESPONSE_CANCEL
                                                : GTK_RESPONSE_ACCEPT);
  } else if (ADW_IS_PASSWORD_ENTRY_ROW(widget)) {
    gtk_editable_set_text(GTK_EDITABLE(widget), value);
  } else if (GTK_IS_MENU_BUTTON(widget)) {
    GMenuModel *menu = gtk_menu_button_get_menu_model(GTK_MENU_BUTTON(widget));
    for (int i = 0; i < g_menu_model_get_n_items(menu); i++) {
      g_autofree char *label = NULL;
      g_autofree char *action = NULL;
      g_menu_model_get_item_attribute(menu, i, G_MENU_ATTRIBUTE_LABEL, "s",
                                      &label);
      g_menu_model_get_item_attribute(menu, i, G_MENU_ATTRIBUTE_ACTION, "s",
                                      &action);
      if (g_strcmp0(value, label) == 0)
        return gtk_widget_activate_action(widget, action, NULL);
    }
    return FALSE;
  } else if (GTK_IS_BUTTON(widget)) {
    g_signal_emit_by_name(widget, "clicked");
  } else {
    return gtk_widget_activate(widget);
  }
  return TRUE;
}

static gboolean command(int fd, GIOCondition condition, gpointer data) {
  static const char advance_scan[] = "advance-scan-clock ";
  (void)fd;
  (void)condition;
  (void)data;
  char line[4096];
  if (!fgets(line, sizeof(line), stdin))
    return G_SOURCE_REMOVE;
  g_strchomp(line);
  if (g_str_equal(line, "inspect")) {
    GListModel *windows = gtk_window_get_toplevels();
    g_ptr_array_set_size(widgets, 0);
    for (guint i = 0; i < g_list_model_get_n_items(windows); i++) {
      g_autoptr(GtkWidget) window = g_list_model_get_item(windows, i);
      inspect(window, NULL);
    }
  } else if (g_str_equal(line, "events")) {
    for (guint i = 0; i < events->len; i++)
      puts(g_ptr_array_index(events, i));
    g_ptr_array_set_size(events, 0);
  } else if (g_str_has_prefix(line, advance_scan)) {
    gint64 seconds;
    if (scan_clock.now_us > 0 &&
        g_ascii_string_to_signed(line + sizeof(advance_scan) - 1, 10, 1,
                                 (G_MAXINT64 - scan_clock.now_us) /
                                     G_USEC_PER_SEC,
                                 &seconds, NULL)) {
      scan_clock.now_us += seconds * G_USEC_PER_SEC;
      scan_clock.manual = TRUE;
      puts("ok");
    }
  } else {
    char *value = NULL;
    guint index = g_ascii_strtoull(line, &value, 10);
    if (index < widgets->len &&
        act(g_ptr_array_index(widgets, index), g_strstrip(value)))
      puts("ok");
  }
  puts(".");
  fflush(stdout);
  return G_SOURCE_CONTINUE;
}

int __real_main(int argc, char **argv);
int __wrap_main(int argc, char **argv) {
  if (geteuid() == 0 || !g_getenv("BDD_RUNTIME"))
    return 1;
  widgets = g_ptr_array_new_with_free_func(g_object_unref);
  events = g_ptr_array_new_with_free_func(g_free);
  g_unix_fd_add(STDIN_FILENO, G_IO_IN, command, NULL);
  int result = __real_main(argc, argv);
  g_ptr_array_unref(widgets);
  g_ptr_array_unref(events);
  return result;
}
