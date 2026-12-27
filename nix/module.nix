{
  config,
  lib,
  pkgs,
  ...
}:
let
  cfg = config.programs.nm-sidebar;
  packageSet = import ./nixpkgs.nix { inherit pkgs; };
  resolvconf = config.networking.resolvconf;
  resolvconfPackage = if resolvconf.enable then resolvconf.package else null;
  applicationPackage = cfg.package.out or cfg.package;
  integrationPackage = cfg.package.integration or cfg.package;
in
{
  options.programs.nm-sidebar = {
    enable = lib.mkEnableOption "Network Manager Sidebar";
    package = lib.mkOption {
      type = lib.types.package;
      default = packageSet.callPackage ../package.nix { };
      apply =
        package:
        if package ? override && package ? withUserspaceBackend && package ? resolvconfPackage then
          package.override {
            withUserspaceBackend = cfg.amneziawg.userspaceBackend;
            inherit resolvconfPackage;
          }
        else
          package;
      description = "Sidebar package. The module applies the AmneziaWG userspace backend setting and the host's resolvconf configuration.";
    };
    amneziawg = {
      enable = lib.mkEnableOption "privileged AmneziaWG management through system D-Bus";
      authorizedUsers = lib.mkOption {
        type = lib.types.listOf lib.types.str;
        default = [ ];
        example = [ "alice" ];
        description = "Users allowed to manage AmneziaWG from an active local session. Empty denies access by default.";
      };
      userspaceBackend = lib.mkOption {
        type = lib.types.bool;
        default = true;
        description = "Include amneziawg-go as a fallback when the kernel module is unavailable.";
      };
    };
  };

  config = lib.mkIf cfg.enable (
    lib.mkMerge [
      {
        assertions = [
          {
            assertion = config.networking.networkmanager.enable;
            message = "nm-sidebar requires the existing NixOS NetworkManager service (networking.networkmanager.enable).";
          }
        ];
        environment.systemPackages = [ applicationPackage ];
        security.polkit.enable = true;
      }
      (lib.mkIf cfg.amneziawg.enable {
        assertions = [
          {
            assertion = cfg.package ? integration;
            message = "nm-sidebar AmneziaWG integration requires a package with an integration output.";
          }
          {
            assertion =
              cfg.package.withUserspaceBackend or null == cfg.amneziawg.userspaceBackend
              && cfg.package ? resolvconfPackage
              && cfg.package.resolvconfPackage == resolvconfPackage;
            message = "nm-sidebar requires a package matching the AmneziaWG userspace backend setting and the host's resolvconf configuration.";
          }
        ];
        # D-Bus reads the dedicated output directly; polkit discovers its
        # action through the system profile's share/polkit-1 directory.
        environment.systemPackages = [ integrationPackage ];
        services.dbus.packages = [ integrationPackage ];
        systemd.packages = [ integrationPackage ];
        security.polkit.extraConfig = lib.mkIf (cfg.amneziawg.authorizedUsers != [ ]) ''
          polkit.addRule(function(action, subject) {
            if (action.id == "dev.relz.NmSidebar.manage-amneziawg" &&
                ${builtins.toJSON cfg.amneziawg.authorizedUsers}.indexOf(subject.user) !== -1 &&
                subject.local && subject.active) {
              return polkit.Result.YES;
            }
          });
        '';
      })
    ]
  );
}
