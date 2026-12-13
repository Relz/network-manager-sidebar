#ifndef NETWORK_SIDEBAR_GUI_WIFI_AUTH_PRESENTER_H
#define NETWORK_SIDEBAR_GUI_WIFI_AUTH_PRESENTER_H

#include "actions/network_actions.h"

#include <gtk/gtk.h>

G_BEGIN_DECLS

typedef struct _NetworkSidebarWifiAuthPresenter NetworkSidebarWifiAuthPresenter;
typedef void (*NetworkSidebarWifiAuthMessageCallback)(const char *message,
                                                      gpointer user_data);

NetworkSidebarWifiAuthPresenter *network_sidebar_wifi_auth_presenter_new(
    NetworkSidebarActions *actions,
    NetworkSidebarWifiAuthMessageCallback message, gpointer user_data);
void network_sidebar_wifi_auth_presenter_set_parent(
    NetworkSidebarWifiAuthPresenter *presenter, GtkWindow *parent);
/* TRUE when a password prompt or editor handles the credential request. */
gboolean network_sidebar_wifi_auth_presenter_present(
    NetworkSidebarWifiAuthPresenter *presenter,
    const NetworkSidebarConnectionUpdate *update);
/* Cancel outstanding password dialogs. */
void network_sidebar_wifi_auth_presenter_free(
    NetworkSidebarWifiAuthPresenter *presenter);

G_END_DECLS

#endif
