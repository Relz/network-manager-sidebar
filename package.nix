{
  lib,
  stdenv,
  meson,
  ninja,
  pkg-config,
  wrapGAppsHook4,
  makeWrapper,
  writeShellScriptBin,
  glib,
  gtk4,
  libadwaita,
  networkmanager,
  gtk4-layer-shell,
  polkit,
  json-glib,
  adwaita-icon-theme,
  networkmanagerapplet,
  amneziawg-tools,
  amneziawg-go,
  bash,
  coreutils,
  gnugrep,
  gnused,
  gawk,
  findutils,
  procps,
  iproute2,
  nftables,
  iptables,
  withUserspaceBackend ? true,
  # Only the host administrator or NixOS module knows who manages resolv.conf.
  resolvconfPackage ? null,
}:
let
  versionLine =
    lib.findFirst (line: builtins.match "[[:space:]]*version:.*" line != null)
      (throw "The Meson project version is missing")
      (lib.splitString "\n" (builtins.readFile ./meson.build));

  # The GUI reads .name files, but the editor loads the corresponding shared
  # libraries. Use the distribution's editor with its own GTK/GIO modules.
  hostEditor = writeShellScriptBin "nm-connection-editor" ''
    unset GDK_PIXBUF_MODULE_FILE GIO_EXTRA_MODULES
    exec /usr/bin/nm-connection-editor "$@"
  '';
  # Without a host editor, keep the Nix editor available for WireGuard without
  # asking it to load automatically discovered distribution plugins.
  fallbackEditor = writeShellScriptBin "nm-connection-editor" ''
    unset NM_VPN_PLUGIN_DIR
    exec ${lib.getExe' networkmanagerapplet "nm-connection-editor"} "$@"
  '';
  vpnEnvironment = root: ''
    if [[ ! -v NM_VPN_PLUGIN_DIR ]]; then
      for nm_sidebar_plugin in ${root}/usr/{lib,lib64,lib/*-linux-gnu*}/NetworkManager/VPN/*.name; do
        [[ -f "$nm_sidebar_plugin" ]] || continue
        export NM_VPN_PLUGIN_DIR="''${nm_sidebar_plugin%/*}"
        # The GUI wrapper can inherit discovery from the development shell.
        export NM_SIDEBAR_AUTO_VPN_PLUGIN_DIR="$NM_VPN_PLUGIN_DIR"
        break
      done
      unset nm_sidebar_plugin
    fi
    if [[ -x ${root}/usr/bin/nm-connection-editor &&
          ( -n ''${NM_VPN_PLUGIN_DIR:-} || -d ${root}/etc/NetworkManager/VPN ) ]]; then
      nm_sidebar_editor=${hostEditor}/bin
    elif [[ -n ''${NM_VPN_PLUGIN_DIR:-} &&
            $NM_VPN_PLUGIN_DIR == "''${NM_SIDEBAR_AUTO_VPN_PLUGIN_DIR:-}" ]]; then
      nm_sidebar_editor=${fallbackEditor}/bin
    else
      nm_sidebar_editor=${lib.makeBinPath [ networkmanagerapplet ]}
    fi
    if [[ "''${PATH-}:" != "$nm_sidebar_editor:"* ]]; then
      export PATH="$nm_sidebar_editor''${PATH:+:$PATH}"
    fi
    unset nm_sidebar_editor
  '';

  resolvconfExe = if resolvconfPackage == null then null else lib.getExe resolvconfPackage;

  # This is also the inspection path: inspection and awg-quick must see the
  # same firewall implementations, rather than the invoking user's PATH.
  awgTools = [
    amneziawg-tools
    bash
    coreutils
    gnugrep
    gnused
    gawk
    findutils
    procps
    iproute2
    nftables
    iptables
  ]
  ++ lib.optional (resolvconfPackage != null) resolvconfPackage
  ++ lib.optional withUserspaceBackend amneziawg-go;
  # Trust the same outputs used by getExe and the tool search path.
  awgToolOutputs = map lib.getBin awgTools;
  awgPath = lib.makeSearchPath "bin" awgToolOutputs + ":" + lib.makeSearchPath "sbin" awgToolOutputs;
  awgIntegrationFiles = [
    "share/dbus-1/system-services/dev.relz.NmSidebar.AmneziaWG.service"
    "share/dbus-1/system.d/dev.relz.NmSidebar.AmneziaWG.conf"
    "share/polkit-1/actions/dev.relz.NmSidebar.amneziawg.policy"
  ];
in
stdenv.mkDerivation {
  pname = "nm-sidebar";
  version = builtins.head (builtins.match "[[:space:]]*version: '([^']+)',[[:space:]]*" versionLine);
  outputs = [
    "out"
    "integration"
  ];

  src = lib.fileset.toSource {
    root = ./.;
    fileset = lib.fileset.unions [
      ./meson.build
      ./meson.options
      ./src
      ./data
      # Meson configures the test drivers even when it skips building them.
      ./tests/functional/meson.build
      ./tests/functional/drivers
      ./nm-sidebar.css
      ./LICENSE
    ];
  };

  strictDeps = true;
  nativeBuildInputs = [
    meson
    ninja
    pkg-config
    # Runtime plugin discovery needs the shell wrapper's --run option.
    (wrapGAppsHook4.override { inherit makeWrapper; })
  ];
  buildInputs = [
    glib
    gtk4
    libadwaita
    networkmanager
    gtk4-layer-shell
    polkit
    json-glib
    adwaita-icon-theme
  ];

  mesonFlags = [
    # Keep the temporary build directory out of the GUI binary.
    "-Ddevelopment-css=false"
    "-Dsystemd=enabled"
    "-Dawg-store-paths=@prefix@,${lib.concatMapStringsSep "," toString awgToolOutputs}"
    "-Dawg-quick-path=${lib.getExe' amneziawg-tools "awg-quick"}"
    (
      if resolvconfExe == null then "-Dawg-resolvconf=false" else "-Dawg-resolvconf-path=${resolvconfExe}"
    )
    "-Dawg-tool-path=${awgPath}"
    "-Dawg-subprocess-path=${awgPath}"
    "-Dawg-systemd-service=nm-sidebar-amneziawg.service"
  ];

  # NixOS also discovers D-Bus files through environment.systemPackages.
  # Keep registration separate from the application output so the module can
  # opt in without rebuilding a different variant of the application.
  postInstall = ''
    for path in ${lib.escapeShellArgs awgIntegrationFiles}; do
      moveToOutput "$path" "$integration"
    done

    mkdir -p "$integration/lib/systemd/system"
    cat > "$integration/lib/systemd/system/nm-sidebar-amneziawg.service" <<EOF
    [Unit]
    Description=Network Manager Sidebar AmneziaWG service
    Requires=dbus.service
    After=dbus.service polkit.service

    [Service]
    Type=dbus
    BusName=dev.relz.NmSidebar.AmneziaWG
    ExecStart=$out/libexec/nm-sidebar/nm-sidebar-awg-service
    User=root
    Group=root
    UMask=0077
    # The runner cleans up helpers. Released userspace tunnels must outlive it.
    KillMode=process
    EOF
  '';

  # Automatic wrapping includes every bin/libexec executable. Only the GUI
  # needs GTK variables; the CLI and both privileged programs remain native.
  dontWrapGApps = true;
  preFixup = ''
    wrapGApp "$out/libexec/nm-sidebar/nm-sidebar-gui" \
      --prefix XDG_DATA_DIRS : "${adwaita-icon-theme}/share" \
      --run ${lib.escapeShellArg (vpnEnvironment "")}
  '';

  doInstallCheck = true;
  installCheckPhase = ''
    runHook preInstallCheck

    # Try the same setup used by the GUI and shell against a synthetic host.
    cat > vpn-environment.sh <<'EOF'
    ${vpnEnvironment "./host"}
    EOF
    checkVpnEnvironment() (
      source ./vpn-environment.sh
      test "''${NM_VPN_PLUGIN_DIR-unset}" = "$1"
      test "$(command -v nm-connection-editor)" = "$2/bin/nm-connection-editor"
      # Launching the GUI from the shell runs setup again with exported state.
      bash -eu -c '
        source ./vpn-environment.sh
        test "''${NM_VPN_PLUGIN_DIR-unset}" = "$1"
        test "$PATH" = "$2"
      ' -- "$1" "$PATH"
    )
    unset NM_VPN_PLUGIN_DIR NM_SIDEBAR_AUTO_VPN_PLUGIN_DIR
    checkVpnEnvironment unset ${lib.getBin networkmanagerapplet}
    mkdir -p host/usr/{lib,lib64}/NetworkManager/VPN host/usr/bin
    touch host/usr/lib64/NetworkManager/VPN/test.name
    checkVpnEnvironment ./host/usr/lib64/NetworkManager/VPN ${fallbackEditor}
    (
      source ./vpn-environment.sh
      NM_VPN_PLUGIN_DIR=/custom checkVpnEnvironment /custom ${lib.getBin networkmanagerapplet}
    )
    touch host/usr/lib/NetworkManager/VPN/test.name host/usr/bin/nm-connection-editor
    chmod +x host/usr/bin/nm-connection-editor
    checkVpnEnvironment ./host/usr/lib/NetworkManager/VPN ${hostEditor}
    NM_VPN_PLUGIN_DIR=/custom checkVpnEnvironment /custom ${hostEditor}
    NM_VPN_PLUGIN_DIR= checkVpnEnvironment "" ${lib.getBin networkmanagerapplet}

    env -u DISPLAY -u WAYLAND_DISPLAY "$out/bin/nm-sidebar" --help
    runtime=$(mktemp -d)
    if XDG_RUNTIME_DIR="$runtime" "$out/bin/nm-sidebar" --hide >probe.log 2>&1; then
      echo "An IPC-only command unexpectedly succeeded without a listener" >&2
      exit 1
    fi
    grep -F "no running instance" probe.log
    rmdir "$runtime"
    test -x "$out/libexec/nm-sidebar/nm-sidebar-gui"
    grep -Fq '${adwaita-icon-theme}/share' "$out/libexec/nm-sidebar/nm-sidebar-gui"
    ${lib.optionalString (resolvconfExe != null) ''
      test -x "${resolvconfExe}"
    ''}
    test -x "$out/libexec/nm-sidebar/nm-sidebar-awg-service"
    test -x "$out/libexec/nm-sidebar/nm-sidebar-awg-helper"
    test -f "$out/share/nm-sidebar/nm-sidebar.css"
    desktop="$out/share/applications/dev.relz.NmSidebar.desktop"
    grep -Fx "Exec=\"$out/bin/nm-sidebar\" --show" "$desktop"
    grep -Fx 'Icon=dev.relz.NmSidebar' "$desktop"
    test -f "$out/share/icons/hicolor/scalable/apps/dev.relz.NmSidebar.svg"
    grep -Fx "ExecStart=\"$out/bin/nm-sidebar\" --background" \
      "$out/share/systemd/user/nm-sidebar.service"
    for path in ${lib.escapeShellArgs awgIntegrationFiles}; do
      test ! -e "$out/$path"
      test -f "$integration/$path"
    done
    grep -Fx "Exec=$out/libexec/nm-sidebar/nm-sidebar-awg-service" \
      "$integration/share/dbus-1/system-services/dev.relz.NmSidebar.AmneziaWG.service"
    grep -Fx "SystemdService=nm-sidebar-amneziawg.service" \
      "$integration/share/dbus-1/system-services/dev.relz.NmSidebar.AmneziaWG.service"
    unit=lib/systemd/system/nm-sidebar-amneziawg.service
    test ! -e "$out/$unit"
    grep -Fx "ExecStart=$out/libexec/nm-sidebar/nm-sidebar-awg-service" "$integration/$unit"
    for setting in 'Requires=dbus.service' 'After=dbus.service polkit.service' \
                   'Type=dbus' 'BusName=dev.relz.NmSidebar.AmneziaWG' \
                   'User=root' 'Group=root' 'UMask=0077' 'KillMode=process'; do
      grep -Fx "$setting" "$integration/$unit"
    done
    if readelf -d "$out/bin/nm-sidebar" | grep -E 'NEEDED.*(libgtk|libadwaita|libnm\.)'; then
      echo "The CLI must remain GTK/libnm-free" >&2
      exit 1
    fi
    runHook postInstallCheck
  '';

  passthru = {
    inherit withUserspaceBackend resolvconfPackage;
    vpnEnvironment = vpnEnvironment "";
  };

  meta = {
    description = "GTK4/libadwaita NetworkManager sidebar for layer-shell Wayland desktops";
    homepage = "https://github.com/Relz/network-manager-sidebar";
    license = lib.licenses.gpl3Plus;
    mainProgram = "nm-sidebar";
    outputsToInstall = [ "out" ];
    platforms = lib.platforms.linux;
  };
}
