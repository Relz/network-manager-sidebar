#ifndef NETWORK_SIDEBAR_ACTIONS_CONNECTION_EVENT_H
#define NETWORK_SIDEBAR_ACTIONS_CONNECTION_EVENT_H

#include "data/connection_state.h"

G_BEGIN_DECLS

typedef enum {
  NETWORK_SIDEBAR_CONNECTION_ADMITTED,
  NETWORK_SIDEBAR_CONNECTION_ACCEPTED,
  NETWORK_SIDEBAR_CONNECTION_REJECTED,
  NETWORK_SIDEBAR_CONNECTION_SUCCEEDED,
  NETWORK_SIDEBAR_CONNECTION_ACTIVATION_FAILED,
  NETWORK_SIDEBAR_CONNECTION_ACTIVATION_LOST,
  NETWORK_SIDEBAR_CONNECTION_DEVICE_REMOVED,
  NETWORK_SIDEBAR_CONNECTION_CANCELLED,
} NetworkSidebarConnectionEvent;

typedef struct {
  NetworkSidebarConnectionEvent event;
  /* Supplied at admission. */
  NetworkSidebarConnectionAction action;
  const char *name;
  /* Supplied with the method reply or observed activation outcome. */
  NMActiveConnection *active;
  NMActiveConnectionStateReason reason;
  const GError *error;
} NetworkSidebarConnectionUpdate;

/* All fields are borrowed. request identifies one attempt until its terminal
 * update. */
typedef void (*NetworkSidebarConnectionNotify)(
    gconstpointer request, const NetworkSidebarConnectionUpdate *update,
    gpointer user_data);

G_END_DECLS

#endif
