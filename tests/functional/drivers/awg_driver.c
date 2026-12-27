/* Exercise the helper's profile, switching, rollback and removal code with
 * private storage and no privileged service, network tools or kernel links. */
#include "awg_link.h"
#include "helper/amneziawg_dns.h"
#include "helper/amneziawg_firewall.h"
#include "helper/amneziawg_helper_quick.h"
#include "helper/amneziawg_helper_remove.h"
#include "helper/amneziawg_helper_switch.h"
#include "helper/amneziawg_helper_tunnel.h"

#include <limits.h>
#include <unistd.h>

/* A saved profile and its runtime snapshot have the same basename. Record
 * their storage areas and the point at which removal has been synced. */
gboolean __real_awg_helper_storage_remove_and_sync(const AwgHelperStorage *,
                                                   AwgHelperStorageArea,
                                                   const char *);
gboolean
__wrap_awg_helper_storage_remove_and_sync(const AwgHelperStorage *storage,
                                          AwgHelperStorageArea area,
                                          const char *name) {
  if (!__real_awg_helper_storage_remove_and_sync(storage, area, name))
    return FALSE;
  if (area != AWG_HELPER_STORAGE_STAGING)
    g_printerr("removed %s/%s\n",
               area == AWG_HELPER_STORAGE_CONFIG ? "saved" : "runtime", name);
  return TRUE;
}

gboolean network_sidebar_amneziawg_link_observe(
    const char *name, const char *token,
    NetworkSidebarAmneziaWGLinkObservation *observation) {
  observe_link(".", name, token, observation);
  return TRUE;
}

gboolean awg_firewall_capture_scope(gint64 deadline, guint *scope) {
  (void)deadline;
  *scope = NETWORK_SIDEBAR_AMNEZIAWG_FIREWALL_NFT;
  return TRUE;
}

AwgFirewallState awg_firewall_probe(const char *name, guint scope,
                                    gint64 deadline) {
  (void)name;
  (void)scope;
  (void)deadline;
  return g_file_test("fail-cleanup", G_FILE_TEST_EXISTS) ? AWG_FIREWALL_UNKNOWN
                                                         : AWG_FIREWALL_ABSENT;
}

gboolean dns_config_present(const NetworkSidebarAmneziaWGDnsConfig *dns) {
  return dns->servers->len || dns->domains->len;
}

DnsChangeResult dns_select_backend(const NetworkSidebarAmneziaWGDnsConfig *dns,
                                   NetworkSidebarAmneziaWGDnsBackend *backend,
                                   gint64 deadline) {
  (void)deadline;
  *backend = NETWORK_SIDEBAR_AMNEZIAWG_DNS_BACKEND_NONE;
  return dns_config_present(dns) ? DNS_CHANGE_UNAVAILABLE : DNS_CHANGE_OK;
}

DnsChangeOutcome
dns_apply_selected(const NetworkSidebarAmneziaWGLinkIdentity *identity,
                   const NetworkSidebarAmneziaWGDnsConfig *dns,
                   NetworkSidebarAmneziaWGDnsBackend backend, gint64 deadline) {
  (void)identity;
  (void)dns;
  (void)backend;
  (void)deadline;
  g_error("Unexpected DNS request");
}

DnsChangeOutcome
dns_revert_selected(const NetworkSidebarAmneziaWGLinkIdentity *identity,
                    NetworkSidebarAmneziaWGDnsBackend backend,
                    gint64 deadline) {
  return dns_apply_selected(identity, NULL, backend, deadline);
}

AwgQuickResult awg_helper_quick_run(const char *command, const char *path,
                                    guint8 **output, gsize *length,
                                    gint64 deadline) {
  (void)deadline;
  AwgQuickResult result = {.execution = AWG_QUICK_MAY_HAVE_RUN};
  if (g_str_equal(command, "strip")) {
    g_autofree char *contents = NULL;
    if (!g_file_get_contents(path + 1, &contents, NULL, NULL)) {
      result.status = NETWORK_SIDEBAR_AMNEZIAWG_HELPER_INPUT_FAILED;
      return result;
    }
    /* DNS is the only awg-quick directive used by the fixtures. */
    g_auto(GStrv) lines = g_strsplit(contents, "\n", -1);
    GString *protocol = g_string_new(NULL);
    for (gsize i = 0; lines[i] != NULL; i++) {
      if (*lines[i] && !g_str_has_prefix(lines[i], "DNS = "))
        g_string_append_printf(protocol, "%s\n", lines[i]);
    }
    *length = protocol->len;
    *output = (guint8 *)g_string_free(protocol, FALSE);
    return result;
  }
  g_autofree char *name = g_path_get_basename(path);
  g_assert(g_str_has_suffix(name, ".conf"));
  name[strlen(name) - 5] = '\0';
  g_autofree char *link = g_build_filename("links", name, NULL);
  if (g_str_equal(command, "down")) {
    if (unlink(link) != 0)
      result.status = NETWORK_SIDEBAR_AMNEZIAWG_HELPER_AWG_QUICK_FAILED;
    else
      g_printerr("down %s\n", name);
    return result;
  }
  g_assert_cmpstr(command, ==, "up");
  g_printerr("up %s\n", name);
  g_autofree char *journal =
      g_build_filename("." NETWORK_SIDEBAR_AMNEZIAWG_RUNTIME_DIR, name, NULL);
  g_autofree char *contents = NULL;
  gsize size = 0;
  NetworkSidebarAmneziaWGRuntimeMarker marker = {0};
  if (!g_file_get_contents(journal, &contents, &size, NULL) ||
      !network_sidebar_amneziawg_runtime_marker_parse((guint8 *)contents, size,
                                                      &marker) ||
      !g_file_set_contents(link, marker.link_token, -1, NULL))
    result.status = NETWORK_SIDEBAR_AMNEZIAWG_HELPER_RUNTIME_FAILED;
  else if (g_file_test("fail-up", G_FILE_TEST_EXISTS))
    result.status = NETWORK_SIDEBAR_AMNEZIAWG_HELPER_AWG_QUICK_FAILED;
  return result;
}

int main(int argc, char **argv) {
  if (argc != 3 || geteuid() == 0 ||
      !g_file_test(".bdd-root", G_FILE_TEST_IS_REGULAR))
    return NETWORK_SIDEBAR_AMNEZIAWG_HELPER_USAGE;
  const char *verb = argv[1];
  const char *name = argv[2];
  char config[64], snapshot[PATH_MAX];
  NetworkSidebarAmneziaWGDeadlines deadlines;
  if (!network_sidebar_amneziawg_deadlines_init(
          verb, g_get_monotonic_time() / 1000, &deadlines))
    return NETWORK_SIDEBAR_AMNEZIAWG_HELPER_USAGE;
  if (!g_str_equal(verb, "list-profiles") &&
      (!network_sidebar_amneziawg_name_is_valid(name) ||
       !awg_helper_storage_make_config_filename(name, config, sizeof(config)) ||
       !awg_helper_storage_make_runtime_config_path(name, snapshot,
                                                    sizeof(snapshot))))
    return NETWORK_SIDEBAR_AMNEZIAWG_HELPER_INVALID_NAME;
  umask(0077);
  gint64 deadline = deadlines.forward_at;
  AwgHelperStorage *storage = awg_helper_storage_open_runtime(deadline);
  if (!storage || !awg_helper_storage_open_profiles(storage))
    return NETWORK_SIDEBAR_AMNEZIAWG_HELPER_FILESYSTEM_FAILED;
  AwgHelperProfiles *profiles = awg_helper_profiles_new(storage);
  NetworkSidebarAmneziaWGHelperExit result =
      NETWORK_SIDEBAR_AMNEZIAWG_HELPER_USAGE;
  if (g_str_equal(verb, "list-profiles")) {
    result = awg_helper_profiles_list(profiles, deadline);
  } else if (g_str_equal(verb, "up")) {
    result = awg_helper_switch_up(storage, profiles, name, &deadlines);
  } else if (g_str_equal(verb, "down")) {
    AwgHelperTunnel *tunnel = awg_helper_tunnel_new(storage);
    result = awg_helper_tunnel_down(tunnel, name, config, snapshot, &deadlines);
    awg_helper_tunnel_free(tunnel);
  } else if (g_str_equal(verb, "delete")) {
    result = awg_helper_remove(storage, profiles, name, &deadlines);
  } else if (g_str_equal(verb, "import") || g_str_equal(verb, "replace")) {
    AwgHelperProfileInput *input =
        awg_helper_profiles_read_input(deadline, &result);
    if (result == NETWORK_SIDEBAR_AMNEZIAWG_HELPER_SUCCESS)
      result = g_str_equal(verb, "import")
                   ? awg_helper_profiles_import(profiles, name, config, input,
                                                deadline)
                   : awg_helper_profiles_replace(profiles, name, config, input,
                                                 deadline);
    awg_helper_profile_input_free(input);
  }
  awg_helper_profiles_free(profiles);
  awg_helper_storage_free(storage);
  return result;
}
