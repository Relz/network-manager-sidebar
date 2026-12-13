#ifndef NETWORK_SIDEBAR_GUI_CONNECTION_PRESENTER_H
#define NETWORK_SIDEBAR_GUI_CONNECTION_PRESENTER_H

#include "actions/connection_event.h"

G_BEGIN_DECLS

typedef struct _NetworkSidebarConnectionPresenter
    NetworkSidebarConnectionPresenter;
/* The message is the fallback when the GUI cannot handle a credential
 * request. Timed progress messages have no corresponding update. */
typedef void (*NetworkSidebarConnectionFeedbackCallback)(
    const char *message, const NetworkSidebarConnectionUpdate *update,
    gpointer user_data);

NetworkSidebarConnectionPresenter *network_sidebar_connection_presenter_new(
    NetworkSidebarConnectionFeedbackCallback present, gpointer user_data);
void network_sidebar_connection_presenter_free(
    NetworkSidebarConnectionPresenter *presenter);
void network_sidebar_connection_presenter_notify(
    gconstpointer request, const NetworkSidebarConnectionUpdate *update,
    gpointer user_data);

G_END_DECLS

#endif
