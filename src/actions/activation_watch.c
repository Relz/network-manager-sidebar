#include "actions/activation_watch.h"

struct _NetworkSidebarActivationWatches {
  GHashTable *by_key;
};

typedef struct {
  NetworkSidebarActivationWatches *owner;
  NMActiveConnection *active;
  gpointer key;
  NetworkSidebarActivationNotify notify;
  gpointer user_data;
  GDestroyNotify destroy;
} ActivationWatch;

static void activation_watch_clear(gpointer data) {
  ActivationWatch *watch = data;
  g_object_unref(watch->active);
  if (watch->destroy != NULL)
    watch->destroy(watch->user_data);
}

static void detach_watch(gpointer data) {
  ActivationWatch *watch = data;
  g_signal_handlers_disconnect_by_data(watch->active, watch);
  if (watch->notify != NULL) {
    NetworkSidebarActivationNotify notify = watch->notify;
    NetworkSidebarConnectionUpdate update = {
        .event = NETWORK_SIDEBAR_CONNECTION_CANCELLED, .active = watch->active};
    watch->notify = NULL;
    notify(&update, watch->user_data);
  }
  g_rc_box_release_full(watch, activation_watch_clear);
}

NetworkSidebarActivationWatches *network_sidebar_activation_watches_new(void) {
  NetworkSidebarActivationWatches *watches =
      g_new0(NetworkSidebarActivationWatches, 1);
  watches->by_key =
      g_hash_table_new_full(g_direct_hash, g_direct_equal, NULL, detach_watch);
  return watches;
}

void network_sidebar_activation_watches_free(
    NetworkSidebarActivationWatches *watches) {
  g_hash_table_unref(watches->by_key);
  g_free(watches);
}

void network_sidebar_activation_watch_cancel(
    NetworkSidebarActivationWatches *watches, gconstpointer key) {
  if (watches != NULL)
    g_hash_table_remove(watches->by_key, key);
}

static void observe_activation(ActivationWatch *watch,
                               NMActiveConnectionState state,
                               NMActiveConnectionStateReason reason) {
  NetworkSidebarConnectionUpdate update = {.active = watch->active,
                                           .reason = reason};
  if (state == NM_ACTIVE_CONNECTION_STATE_DEACTIVATED)
    update.event = NETWORK_SIDEBAR_CONNECTION_ACTIVATION_FAILED;
  else if (nm_object_get_client(NM_OBJECT(watch->active)) == NULL)
    update.event = NETWORK_SIDEBAR_CONNECTION_ACTIVATION_LOST;
  else if (state == NM_ACTIVE_CONNECTION_STATE_ACTIVATED)
    update.event = NETWORK_SIDEBAR_CONNECTION_SUCCEEDED;
  else
    return;

  /* Release the key before notifying; the callback can start another watch. */
  NetworkSidebarActivationNotify notify = watch->notify;
  g_rc_box_acquire(watch);
  watch->notify = NULL;
  g_hash_table_remove(watch->owner->by_key, watch->key);
  notify(&update, watch->user_data);
  g_rc_box_release_full(watch, activation_watch_clear);
}

static void observe_current_state(ActivationWatch *watch) {
  observe_activation(watch, nm_active_connection_get_state(watch->active),
                     nm_active_connection_get_state_reason(watch->active));
}

static void on_state_changed(NMActiveConnection *active, guint state,
                             guint reason, gpointer data) {
  (void)active;
  observe_activation(data, state, reason);
}

static void on_client_changed(GObject *object, GParamSpec *pspec,
                              gpointer data) {
  (void)object;
  (void)pspec;
  observe_current_state(data);
}

void network_sidebar_activation_watch_start(
    NetworkSidebarActivationWatches *watches, gpointer key,
    NMActiveConnection *active, NetworkSidebarActivationNotify notify,
    gpointer user_data, GDestroyNotify destroy) {
  if (watches == NULL || active == NULL) {
    if (destroy != NULL)
      destroy(user_data);
    return;
  }
  ActivationWatch *watch = g_rc_box_new0(ActivationWatch);
  watch->owner = watches;
  watch->active = g_object_ref(active);
  watch->key = key;
  watch->notify = notify;
  watch->user_data = user_data;
  watch->destroy = destroy;
  g_signal_connect(active, "state-changed", G_CALLBACK(on_state_changed),
                   watch);
  g_signal_connect(active, "notify::client", G_CALLBACK(on_client_changed),
                   watch);
  g_hash_table_replace(watches->by_key, key, g_rc_box_acquire(watch));
  if (watch->notify != NULL) {
    NetworkSidebarConnectionUpdate accepted = {
        .event = NETWORK_SIDEBAR_CONNECTION_ACCEPTED, .active = active};
    notify(&accepted, user_data);
    /* Acceptance may synchronously complete, cancel or replace this watch. */
    if (watch->notify != NULL)
      observe_current_state(watch);
  }
  g_rc_box_release_full(watch, activation_watch_clear);
}
