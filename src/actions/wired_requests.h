#ifndef NETWORK_SIDEBAR_ACTIONS_WIRED_REQUESTS_H
#define NETWORK_SIDEBAR_ACTIONS_WIRED_REQUESTS_H

#include "actions/connection_event.h"
#include "data/wired.h"

G_BEGIN_DECLS

typedef struct _NetworkSidebarWiredRequests NetworkSidebarWiredRequests;

/* Each admission has a distinct command, even when its target is unchanged.
 * The terminal update is delivered after the reservation has been released. */
typedef void (*NetworkSidebarWiredNotify)(
    const NetworkSidebarWiredTarget *command,
    const NetworkSidebarConnectionUpdate *update, gpointer user_data);

NetworkSidebarWiredRequests *
network_sidebar_wired_requests_new(NetworkSidebarWiredNotify notify,
                                   gpointer user_data);
/* Terminal: drop observations and reservations; ignore late method replies. */
void network_sidebar_wired_requests_stop(NetworkSidebarWiredRequests *requests);
void network_sidebar_wired_requests_free(NetworkSidebarWiredRequests *requests);
NetworkSidebarWiredPort
network_sidebar_wired_requests_get_port(NetworkSidebarWiredRequests *requests,
                                        NMClient *client, NMDevice *device);
/* Revalidate and reserve the expected target before notifying observers.
 * Returns an owned command, or NULL if the target is no longer valid. */
NetworkSidebarWiredTarget *network_sidebar_wired_requests_try_begin(
    NetworkSidebarWiredRequests *requests, NMClient *client,
    const NetworkSidebarWiredTarget *expected);
/* Pass the accepted activation (or the disconnect target), or NULL on
 * rejection. */
void network_sidebar_wired_requests_replied(
    NetworkSidebarWiredRequests *requests,
    const NetworkSidebarWiredTarget *command, NMActiveConnection *active,
    const GError *error);

G_END_DECLS

#endif
