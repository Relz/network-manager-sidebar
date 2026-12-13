#include "gui/dialog.h"

static void on_dialog_backdrop_released(GtkGestureClick *gesture, int n_press,
                                        double x, double y,
                                        gpointer user_data) {
  AdwDialog *dialog = user_data;
  GtkWidget *picked;
  (void)n_press;

  picked = gtk_widget_pick(GTK_WIDGET(dialog), x, y, GTK_PICK_DEFAULT);
  if (picked != NULL &&
      g_strcmp0(gtk_widget_get_css_name(picked), "dimming") == 0) {
    gtk_gesture_set_state(GTK_GESTURE(gesture), GTK_EVENT_SEQUENCE_CLAIMED);
    adw_dialog_close(dialog);
  }
}

void network_sidebar_dialog_close_on_backdrop_click(AdwDialog *dialog) {
  GtkGesture *backdrop_click = gtk_gesture_click_new();

  gtk_event_controller_set_propagation_phase(
      GTK_EVENT_CONTROLLER(backdrop_click), GTK_PHASE_CAPTURE);
  g_signal_connect(backdrop_click, "released",
                   G_CALLBACK(on_dialog_backdrop_released), dialog);
  gtk_widget_add_controller(GTK_WIDGET(dialog),
                            GTK_EVENT_CONTROLLER(backdrop_click));
}
