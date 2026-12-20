/* Only included while compiling the test filesystem adapters.
 * All directory walks start at the private desktop's temporary root. */
#define _GNU_SOURCE
#include <fcntl.h>
#include <glib.h>
#include <sys/stat.h>
#include <unistd.h>

static int fixture_owner(int result, struct stat *st) {
  if (!result && st->st_uid == geteuid() && st->st_gid == getegid()) {
    st->st_uid = 0;
    st->st_gid = 0;
  }
  return result;
}

#define fstat(fd, st) fixture_owner(fstat(fd, st), st)
#define fstatat(dir, path, st, flags)                                          \
  fixture_owner(fstatat(dir, path, st, flags), st)

#ifdef BDD_RUNTIME_OBSERVER
#include "amneziawg/amneziawg.h"
#undef NETWORK_SIDEBAR_AMNEZIAWG_RUNTIME_DIR
#define NETWORK_SIDEBAR_AMNEZIAWG_RUNTIME_DIR g_getenv("BDD_RUNTIME")
#else
static int fixture_root(const char *path, int flags) {
  if (geteuid() == 0 || !g_str_equal(path, "/") ||
      !g_file_test(".bdd-root", G_FILE_TEST_IS_REGULAR))
    return -1;
  return open(".", flags);
}

#define open(path, flags) fixture_root(path, flags)
#define fchown(fd, uid, gid) fchown(fd, geteuid(), getegid())
#endif
