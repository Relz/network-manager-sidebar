#ifndef NETWORK_SIDEBAR_ACTIONS_ACTIVATION_WATCH_H
#define NETWORK_SIDEBAR_ACTIONS_ACTIVATION_WATCH_H

#include "actions/connection_event.h"

G_BEGIN_DECLS

typedef struct _NetworkSidebarActivationWatches NetworkSidebarActivationWatches;
typedef void (*NetworkSidebarActivationNotify)(
    const NetworkSidebarConnectionUpdate *update, gpointer user_data);

NetworkSidebarActivationWatches *network_sidebar_activation_watches_new(void);
void network_sidebar_activation_watches_free(
    NetworkSidebarActivationWatches *watches);
/* Report acceptance, then success, deactivation (with its final reason), loss
 * of the activation, or cancellation. Delivery may be synchronous. key must
 * remain valid while observed; destroy, if supplied, releases user_data. */
void network_sidebar_activation_watch_start(
    NetworkSidebarActivationWatches *watches, gpointer key,
    NMActiveConnection *active, NetworkSidebarActivationNotify notify,
    gpointer user_data, GDestroyNotify destroy);
void network_sidebar_activation_watch_cancel(
    NetworkSidebarActivationWatches *watches, gconstpointer key);

G_END_DECLS

#endif
