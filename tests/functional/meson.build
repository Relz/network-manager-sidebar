# The GUI reads the helper's actual journals in the private desktop. Only
# these two filesystem adapters see the private root and simulated ownership.
private_fs = ['-include', meson.current_source_dir() / 'drivers/private_storage.h']
bdd_runtime = static_library(
  'bdd-runtime',
  '../../src/amneziawg/runtime_source.c',
  c_args: private_fs + ['-DBDD_RUNTIME_OBSERVER'],
  include_directories: src_include,
  dependencies: [glib_dep, gio_dep],
  build_by_default: false,
)

# Reuse the GUI objects, keeping all test controls out of installed binaries.
executable(
  'nm-sidebar-bdd',
  'drivers/gtk_driver.c',
  objects: [
    gui.extract_all_objects(recursive: false),
    bdd_runtime.extract_all_objects(recursive: false),
  ],
  dependencies: gui_deps,
  link_with: gui_libs,
  link_args: [
    '-Wl,--wrap=main',
    '-Wl,--wrap=network_sidebar_actions_request_scan',
    '-Wl,--wrap=g_get_monotonic_time',
    '-Wl,--wrap=nm_vpn_plugin_info_list_load',
    '-Wl,--wrap=network_sidebar_amneziawg_link_snapshot_observe',
    '-Wl,--wrap=polkit_authority_check_authorization_finish',
    '-Wl,--wrap=adw_alert_dialog_choose',
    '-Wl,--wrap=adw_toast_overlay_add_toast',
    '-Wl,--wrap=gtk_widget_add_css_class',
  ],
  include_directories: src_include,
  build_by_default: false,
)

# The test helper never links the privileged entry point or tools.
bdd_storage = static_library(
  'bdd-storage',
  '../../src/helper/amneziawg_helper_storage.c',
  c_args: private_fs,
  include_directories: src_include,
  dependencies: [glib_dep, gio_dep],
  build_by_default: false,
)
executable(
  'nm-sidebar-awg-bdd',
  'drivers/awg_driver.c',
  objects: awg_operation_objects,
  link_with: bdd_storage,
  link_args: ['-Wl,--wrap=awg_helper_storage_remove_and_sync'],
  dependencies: [glib_dep, gio_dep, threads_dep],
  include_directories: src_include,
  build_by_default: false,
)
