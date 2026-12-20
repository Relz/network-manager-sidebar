#ifndef BDD_AWG_LINK_H
#define BDD_AWG_LINK_H

#include "amneziawg/runtime_journal.h"

/* Snapshot and link files are independent: a successful D-Bus reply does not
 * establish that the requested tunnel is actually active. */
static void observe_link(const char *home, const char *name, const char *token,
                         NetworkSidebarAmneziaWGLinkObservation *observation) {
  g_autofree char *path = g_build_filename(home, "links", name, NULL);
  g_autofree char *contents = NULL;
  *observation = (NetworkSidebarAmneziaWGLinkObservation){0};
  if (g_file_get_contents(path, &contents, NULL, NULL)) {
    observation->named_exists = TRUE;
    observation->named_ifindex = 42;
    if (g_strcmp0(token, contents) == 0) {
      observation->token_matches = 1;
      observation->token_ifindex = 42;
      observation->token_has_expected_name = TRUE;
      g_strlcpy(observation->token_ifname, name,
                sizeof(observation->token_ifname));
    }
  }
}

#endif
