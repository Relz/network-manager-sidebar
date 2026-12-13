#ifndef NETWORK_SIDEBAR_GUI_ACTIVATION_MESSAGES_H
#define NETWORK_SIDEBAR_GUI_ACTIVATION_MESSAGES_H

#include "actions/connection_event.h"

G_BEGIN_DECLS

char *network_sidebar_connection_update_message(
    NetworkSidebarConnectionAction action, const char *name,
    const NetworkSidebarConnectionUpdate *update);
char *network_sidebar_connection_progress_message(
    NetworkSidebarConnectionAction action, const char *name,
    NMActiveConnection *active);

G_END_DECLS

#endif
