let
  pkgs = import ./nixpkgs.nix { };
  python = pkgs.python3.withPackages (ps: [ ps.pytest ]);
  suite = pkgs.lib.fileset.toSource {
    root = ../tests/integration;
    fileset = pkgs.lib.fileset.fileFilter (
      file: file.hasExt "py" || file.name == "pytest.ini"
    ) ../tests/integration;
  };
in
pkgs.testers.runNixOSTest {
  name = "nm-sidebar-amneziawg";

  nodes.machine = {
    imports = [ ./module.nix ];
    # The privileged helper requires root-owned tools even with a single-user host store.
    virtualisation.useNixStoreImage = true;
    virtualisation.writableStore = true;
    networking.networkmanager.enable = true;
    services.resolved.enable = true;
    boot.kernelModules = [ "tun" ];
    environment.systemPackages = [
      pkgs.amneziawg-tools
      pkgs.dbus
    ];
    programs.nm-sidebar = {
      enable = true;
      amneziawg.enable = true;
    };
  };

  testScript = ''
    machine.wait_for_unit("multi-user.target")
    machine.wait_for_unit("systemd-resolved.service")
    print(machine.succeed(
        "NM_SIDEBAR_AWG_UNIT=nm-sidebar-amneziawg.service "
        "${python}/bin/python -B -m pytest -p no:cacheprovider -v ${suite} --disposable-vm",
        timeout=300,
    ))
  '';
}
