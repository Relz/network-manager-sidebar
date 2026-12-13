#include "gui/connection_presenter.h"

#include "gui/activation_messages.h"

#define ACTIVATION_PROGRESS_SECONDS 70

struct _NetworkSidebarConnectionPresenter {
  GHashTable *by_request;
  NetworkSidebarConnectionFeedbackCallback present;
  gpointer user_data;
};

typedef struct {
  NetworkSidebarConnectionPresenter *presenter;
  NetworkSidebarConnectionAction action;
  char *name;
  char *timeout_message;
  guint timeout_source;
} ConnectionFeedback;

static void feedback_free(gpointer data) {
  ConnectionFeedback *feedback = data;
  if (feedback->timeout_source != 0)
    g_source_remove(feedback->timeout_source);
  g_free(feedback->name);
  g_free(feedback->timeout_message);
  g_free(feedback);
}

NetworkSidebarConnectionPresenter *network_sidebar_connection_presenter_new(
    NetworkSidebarConnectionFeedbackCallback present, gpointer user_data) {
  NetworkSidebarConnectionPresenter *presenter =
      g_new0(NetworkSidebarConnectionPresenter, 1);
  presenter->by_request =
      g_hash_table_new_full(g_direct_hash, g_direct_equal, NULL, feedback_free);
  presenter->present = present;
  presenter->user_data = user_data;
  return presenter;
}

void network_sidebar_connection_presenter_free(
    NetworkSidebarConnectionPresenter *presenter) {
  g_hash_table_unref(presenter->by_request);
  g_free(presenter);
}

static gboolean feedback_timeout(gpointer data) {
  /* Posting can synchronously finish the request and free feedback. */
  ConnectionFeedback *feedback = data;
  NetworkSidebarConnectionPresenter *presenter = feedback->presenter;
  g_autofree char *message = g_steal_pointer(&feedback->timeout_message);
  feedback->timeout_source = 0;
  presenter->present(message, NULL, presenter->user_data);
  return G_SOURCE_REMOVE;
}

void network_sidebar_connection_presenter_notify(
    gconstpointer request, const NetworkSidebarConnectionUpdate *update,
    gpointer user_data) {
  NetworkSidebarConnectionPresenter *presenter = user_data;
  ConnectionFeedback *feedback =
      g_hash_table_lookup(presenter->by_request, request);

  if (update->event == NETWORK_SIDEBAR_CONNECTION_ADMITTED) {
    feedback = g_new0(ConnectionFeedback, 1);
    feedback->presenter = presenter;
    feedback->action = update->action;
    feedback->name = g_strdup(update->name);
    g_hash_table_insert(presenter->by_request, (gpointer)request, feedback);
  } else if (feedback == NULL && update->wifi_auth == NULL) {
    return;
  }

  g_autofree char *message = network_sidebar_connection_update_message(
      feedback != NULL ? feedback->action : update->action,
      feedback != NULL ? feedback->name : update->name, update);
  if (update->event == NETWORK_SIDEBAR_CONNECTION_ACCEPTED) {
    feedback->timeout_message = network_sidebar_connection_progress_message(
        feedback->action, feedback->name, update->active);
    feedback->timeout_source = g_timeout_add_seconds(
        ACTIVATION_PROGRESS_SECONDS, feedback_timeout, feedback);
  } else if (feedback != NULL &&
             update->event != NETWORK_SIDEBAR_CONNECTION_ADMITTED) {
    g_hash_table_remove(presenter->by_request, request);
  }
  if (message != NULL || update->wifi_auth != NULL)
    presenter->present(message, update, presenter->user_data);
}
