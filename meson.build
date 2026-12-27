project(
  'nm-sidebar',
  'c',
  version: '1.4.0+dev',
  meson_version: '>=1.1',
  license: 'GPL-3.0-or-later',
  license_files: ['LICENSE'],
  default_options: [
    'c_std=gnu11',
    'warning_level=2',
  ],
)

systemd_opt = get_option('systemd')

glib_dep = dependency('glib-2.0', version: '>= 2.68')
gio_dep = dependency('gio-2.0', version: '>= 2.68')
gtk_dep = dependency('gtk4')
adw_dep = dependency('libadwaita-1', version: '>= 1.6')
nm_dep = dependency('libnm', version: '>= 1.40')
layer_shell_dep = dependency('gtk4-layer-shell-0')
polkit_dep = dependency('polkit-gobject-1')
json_dep = dependency('json-glib-1.0', version: '>= 1.6')
threads_dep = dependency('threads')
src_include = include_directories('src')

installed_css_dir = get_option('prefix') / get_option('datadir') / 'nm-sidebar'
installed_css_path = installed_css_dir / 'nm-sidebar.css'
css_lookup_dir = get_option('development-css') ? meson.project_source_root() : installed_css_dir
installed_gui_path = join_paths(get_option('prefix'), get_option('libexecdir'), 'nm-sidebar', 'nm-sidebar-gui')
installed_awg_helper_path = join_paths(get_option('prefix'), get_option('libexecdir'), 'nm-sidebar', 'nm-sidebar-awg-helper')
installed_awg_service_path = join_paths(get_option('prefix'), get_option('libexecdir'), 'nm-sidebar', 'nm-sidebar-awg-service')

native_args = [
  '-DNETWORK_SIDEBAR_SOURCE_DIR="@0@"'.format(css_lookup_dir),
  '-DNETWORK_SIDEBAR_INSTALLED_CSS_PATH="@0@"'.format(installed_css_path),
  '-DNETWORK_SIDEBAR_INSTALLED_GUI_PATH="@0@"'.format(installed_gui_path),
]

awg_service_args = [
  '-DNETWORK_SIDEBAR_INSTALLED_AWG_HELPER_PATH="@0@"'.format(installed_awg_helper_path),
]

awg_build_configuration = configuration_data()
awg_build_configuration.set10('AWG_RESOLVCONF_ENABLED', get_option('awg-resolvconf'))
foreach setting : ['awg-quick-path', 'awg-resolvconf-path']
  value = get_option(setting)
  if value != '' and not value.startswith('/')
    error('@0@ must be an absolute path'.format(setting))
  endif
  awg_build_configuration.set_quoted(setting.to_upper().replace('-', '_'), value)
endforeach
foreach setting : ['awg-tool-path', 'awg-subprocess-path']
  value = get_option(setting)
  foreach directory : value.split(':')
    if not directory.startswith('/')
      error('@0@ must contain only absolute, nonempty directories'.format(setting))
    endif
  endforeach
  awg_build_configuration.set_quoted(setting.to_upper().replace('-', '_'), value)
endforeach
awg_store_paths = []
foreach path : get_option('awg-store-paths')
  path = path.replace('@prefix@', get_option('prefix'))
  if not path.startswith('/nix/store/') or path.split('/').length() != 4 or path.endswith('/') or path.contains(':')
    error('awg-store-paths must contain Nix store output roots')
  endif
  awg_store_paths += path
endforeach
awg_build_configuration.set_quoted('AWG_STORE_PATHS', ':'.join(awg_store_paths))
configure_file(output: 'amneziawg_build_config.h', configuration: awg_build_configuration)
awg_include = [src_include, include_directories('.')]

amneziawg_sources = [
  'src/amneziawg/amneziawg.c',
  'src/amneziawg/deadline.c',
]

amneziawg_runtime_sources = [
  'src/amneziawg/link_identity.c',
  'src/amneziawg/runtime_journal.c',
]

amneziawg_config_sources = files(
  'src/amneziawg/config.c',
  'src/amneziawg/dns_config.c',
)

amneziawg_controller_sources = [
  'src/amneziawg/admission.c',
  'src/amneziawg/backend.c',
  'src/amneziawg/controller.c',
  'src/amneziawg/import_loader.c',
  'src/amneziawg/inventory.c',
  'src/amneziawg/model.c',
  'src/amneziawg/runtime_source.c',
]

amneziawg_gui_sources = [
  'src/gui/amneziawg_presenter.c',
]

amneziawg_controller_lib = static_library(
  'nm-sidebar-awg-controller',
  amneziawg_sources + amneziawg_runtime_sources + amneziawg_controller_sources,
  dependencies: [glib_dep, gio_dep, polkit_dep],
  include_directories: src_include,
)

amneziawg_messages_lib = static_library(
  'nm-sidebar-awg-messages',
  'src/gui/amneziawg_messages.c',
  dependencies: [glib_dep],
  include_directories: src_include,
)

core_sources = [
  'src/core/command_socket.c',
  'src/core/ipc.c',
  'src/core/ipc_commands.c',
  'src/core/ipc_paths.c',
  'src/core/target_output.c',
]

data_sources = [
  'src/data/connection_state.c',
  'src/data/labels.c',
  'src/data/vpn_profiles.c',
  'src/data/wifi_auth.c',
  'src/data/wired.c',
]

action_sources = [
  'src/actions/activation_watch.c',
  'src/actions/editor_session.c',
  'src/actions/network_actions.c',
  'src/actions/wired_requests.c',
]

section_sources = [
  'src/sections/amneziawg.c',
  'src/sections/connection_info.c',
  'src/sections/helpers.c',
  'src/sections/status.c',
  'src/sections/vpn.c',
  'src/sections/wifi.c',
]

executable(
  'nm-sidebar',
  ['src/cli/main.c', 'src/cli/cli_args.c'] + core_sources,
  dependencies: [glib_dep],
  c_args: native_args,
  include_directories: src_include,
  install: true,
  install_dir: get_option('bindir'),
)

gui_deps = [glib_dep, gio_dep, gtk_dep, adw_dep, nm_dep, layer_shell_dep, polkit_dep]
gui_libs = [amneziawg_controller_lib, amneziawg_messages_lib]
gui = executable(
  'nm-sidebar-gui',
  [
    'src/gui/activation_messages.c',
    'src/gui/app.c',
    'src/gui/command_server.c',
    'src/gui/connection_presenter.c',
    'src/gui/dialog.c',
    'src/gui/layer_shell.c',
    'src/gui/main.c',
    'src/gui/profile_editor_presenter.c',
    'src/gui/profile_import_presenter.c',
    'src/gui/profile_removal.c',
    'src/gui/styles.c',
    'src/gui/wifi_auth_presenter.c',
  ] + core_sources + data_sources + action_sources + section_sources + amneziawg_gui_sources,
  dependencies: gui_deps,
  link_with: gui_libs,
  c_args: native_args,
  include_directories: src_include,
  install: true,
  install_dir: join_paths(get_option('libexecdir'), 'nm-sidebar'),
)

awg_operation_sources = [
  'src/helper/amneziawg_helper_profiles.c',
  'src/helper/amneziawg_helper_remove.c',
  'src/helper/amneziawg_helper_session.c',
  'src/helper/amneziawg_helper_switch.c',
  'src/helper/amneziawg_helper_tunnel.c',
  'src/helper/amneziawg_helper_util.c',
  'src/helper/amneziawg_process.c',
  'src/helper/amneziawg_quick_config.c',
  'src/amneziawg/profile_report.c',
  'src/amneziawg/runtime_journal.c',
] + amneziawg_sources + amneziawg_config_sources

awg_helper = executable(
  'nm-sidebar-awg-helper',
  [
    'src/helper/amneziawg_helper.c',
    'src/helper/amneziawg_helper_quick.c',
    'src/helper/amneziawg_quick_diagnostics.c',
    'src/helper/amneziawg_helper_storage.c',
    'src/helper/amneziawg_dns.c',
    'src/helper/amneziawg_firewall.c',
    'src/helper/amneziawg_executable.c',
    'src/helper/amneziawg_tool.c',
    'src/helper/amneziawg_subprocess.c',
    'src/amneziawg/link_identity.c',
  ] + awg_operation_sources,
  dependencies: [glib_dep, gio_dep, threads_dep, json_dep],
  include_directories: awg_include,
  install: true,
  install_dir: join_paths(get_option('libexecdir'), 'nm-sidebar'),
)

awg_operation_objects = awg_helper.extract_objects(awg_operation_sources)
subdir('tests/functional')

executable(
  'nm-sidebar-awg-service',
  [
    'src/helper/amneziawg_service.c',
    'src/helper/amneziawg_helper_runner.c',
    'src/helper/amneziawg_executable.c',
    'src/helper/amneziawg_policy.c',
    'src/helper/amneziawg_supervisor.c',
    'src/amneziawg/profile_report.c',
  ] + amneziawg_sources,
  dependencies: [glib_dep, gio_dep, polkit_dep],
  c_args: awg_service_args,
  include_directories: awg_include,
  install: true,
  install_dir: join_paths(get_option('libexecdir'), 'nm-sidebar'),
)

awg_policy = configure_file(
  input: 'data/dev.relz.NmSidebar.amneziawg.policy.in',
  output: 'dev.relz.NmSidebar.amneziawg.policy',
  copy: true,
)
install_data(
  awg_policy,
  install_dir: join_paths(get_option('datadir'), 'polkit-1', 'actions'),
)

awg_service_configuration = configuration_data()
awg_service_configuration.set('AWG_SERVICE_PATH', installed_awg_service_path)
awg_systemd_service = get_option('awg-systemd-service')
if awg_systemd_service.contains('\n') or awg_systemd_service.contains('\r')
  error('awg-systemd-service must be a single line')
endif
awg_service_configuration.set('AWG_SYSTEMD_SERVICE', awg_systemd_service == '' ? '' : 'SystemdService=' + awg_systemd_service)
awg_dbus_service = configure_file(
  input: 'data/dev.relz.NmSidebar.AmneziaWG.service.in',
  output: 'dev.relz.NmSidebar.AmneziaWG.service',
  configuration: awg_service_configuration,
)
install_data(
  awg_dbus_service,
  install_dir: join_paths(get_option('datadir'), 'dbus-1', 'system-services'),
)

install_data(
  'data/dev.relz.NmSidebar.AmneziaWG.conf',
  install_dir: join_paths(get_option('datadir'), 'dbus-1', 'system.d'),
)

install_data(
  'nm-sidebar.css',
  install_dir: join_paths(get_option('datadir'), 'nm-sidebar'),
)

# Both Exec fields use double-quoted arguments and reserve % for specifiers.
bindir = join_paths(get_option('prefix'), get_option('bindir'))
quoted_bindir = bindir.replace('\\', '\\\\').replace('"', '\\"').replace('%', '%%')

# The service is just a template. Only auto-detection needs systemd.pc.
install_systemd = systemd_opt.enabled()
if systemd_opt.auto()
  install_systemd = dependency('systemd', required: false).found()
endif
if install_systemd
  # Per-user installations are discovered via XDG_DATA_HOME/systemd/user.
  unit_base = get_option('prefix') == '/usr' ? 'lib' : get_option('datadir')
  configure_file(
    input: 'data/nm-sidebar.service.in',
    output: 'nm-sidebar.service',
    configuration: {'BINDIR': quoted_bindir},
    install_dir: join_paths(unit_base, 'systemd', 'user'),
  )
endif

# Desktop entries decode key-file escapes before parsing the command line.
desktop_bindir = quoted_bindir.replace('$', '\\$').replace('`', '\\`').replace('\\', '\\\\')
configure_file(
  input: 'data/dev.relz.NmSidebar.desktop.in',
  output: 'dev.relz.NmSidebar.desktop',
  configuration: {'BINDIR': desktop_bindir},
  install_dir: join_paths(get_option('datadir'), 'applications'),
)
install_data(
  'data/dev.relz.NmSidebar.svg',
  install_dir: join_paths(get_option('datadir'), 'icons', 'hicolor', 'scalable', 'apps'),
)

if find_program('gtk4-update-icon-cache', 'gtk-update-icon-cache', required: false).found()
  import('gnome').post_install(gtk_update_icon_cache: true)
endif
