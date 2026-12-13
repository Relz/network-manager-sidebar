#ifndef NETWORK_SIDEBAR_GUI_PROFILE_REMOVAL_H
#define NETWORK_SIDEBAR_GUI_PROFILE_REMOVAL_H

#include "actions/network_actions.h"

#include <gtk/gtk.h>

G_BEGIN_DECLS

void network_sidebar_present_profile_removal(GtkWidget *parent,
                                             NetworkSidebarActions *actions,
                                             NMRemoteConnection *connection,
                                             const char *profile_kind);

G_END_DECLS

#endif
