{
  nixpkgs,
  system,
}:
let
  pkgs = import ./nixpkgs.nix { pkgs = nixpkgs.legacyPackages.${system}; };
  inherit (pkgs) lib;
  standalone = import ../default.nix { pkgs = nixpkgs.legacyPackages.${system}; };
  withOpenresolv = standalone.override { resolvconfPackage = pkgs.openresolv; };

  evaluate =
    extraConfig:
    (nixpkgs.lib.nixosSystem {
      modules = [
        ./module.nix
        {
          nixpkgs.hostPlatform = system;
          nixpkgs.pkgs = pkgs;
          boot.isContainer = true;
          fileSystems."/" = {
            device = "none";
            fsType = "tmpfs";
          };
          system.stateVersion = "26.05";
          networking.networkmanager.enable = true;
          networking.useHostResolvConf = false;
          programs.nm-sidebar.enable = true;
        }
        extraConfig
      ];
    }).config;

  basic = evaluate { };
  amneziawgDefault = evaluate {
    programs.nm-sidebar.amneziawg.enable = true;
    # The host's resolver may have a separate bin output and no sbin alias.
    networking.resolvconf.package =
      pkgs.runCommand "host-resolvconf"
        {
          outputs = [
            "out"
            "bin"
          ];
          meta.mainProgram = "resolvconf";
          nativeBuildInputs = [ pkgs.makeWrapper ];
        }
        ''
          mkdir -p "$out" "$bin/bin"
          makeWrapper ${lib.getExe pkgs.openresolv} "$bin/bin/resolvconf"
        '';
  };
  authorizedUsers = [
    "alice"
    "bob"
  ];
  amneziawg = evaluate {
    services.resolved.enable = true;
    programs.nm-sidebar.amneziawg = {
      enable = true;
      inherit authorizedUsers;
    };
  };
  custom = evaluate {
    networking.resolvconf.enable = false;
    programs.nm-sidebar = {
      package = withOpenresolv.overrideAttrs {
        pname = "custom-sidebar";
      };
      amneziawg = {
        enable = true;
        userspaceBackend = false;
      };
    };
  };

  containsPackage = package: lib.any (entry: toString entry == toString package);
  resolvconfDisabled =
    package:
    package.resolvconfPackage == null
    && lib.elem "-Dawg-resolvconf=false" package.mesonFlags
    && !lib.any (lib.hasPrefix "-Dawg-resolvconf-path=") package.mesonFlags;
  usesResolvconf =
    package: resolver:
    package.resolvconfPackage == resolver
    && lib.elem "-Dawg-resolvconf-path=${lib.getExe resolver}" package.mesonFlags
    && lib.any (
      flag:
      lib.hasPrefix "-Dawg-store-paths=" flag
      && lib.elem (toString (lib.getBin resolver)) (lib.splitString "," flag)
    ) package.mesonFlags
    && !lib.elem "-Dawg-resolvconf=false" package.mesonFlags;
  moduleAssertions = config: lib.all (entry: entry.assertion) config.assertions;
  commonChecks = config: {
    "NixOS assertions pass" = moduleAssertions config;
    "application output is installed" =
      containsPackage config.programs.nm-sidebar.package.out config.environment.systemPackages;
    "polkit is enabled" = config.security.polkit.enable;
  };
  integrationChecks =
    config:
    let
      package = config.programs.nm-sidebar.package;
    in
    commonChecks config
    // {
      "integration output is installed" =
        containsPackage package.integration config.environment.systemPackages;
      "system D-Bus discovers integration" =
        containsPackage package.integration config.services.dbus.packages;
      "systemd discovers the packaged unit" = containsPackage package.integration config.systemd.packages;
    };

  # Force every assertion before producing a derivation. This makes --no-build
  # useful, and the resulting checks do not depend on a NixOS system build.
  check =
    name: assertions:
    assert lib.all (label: lib.assertMsg assertions.${label} "${name}: ${label}") (
      builtins.attrNames assertions
    );
    pkgs.runCommand name { } ''
      touch "$out"
    '';
in
{
  standalone-resolver = check "nm-sidebar-standalone-resolver" {
    "resolvconf is disabled by default" = resolvconfDisabled standalone;
    "openresolv can be enabled explicitly" = usesResolvconf withOpenresolv pkgs.openresolv;
  };
  # Exercise the installation check with the host's bin-only resolver.
  nixos-resolver-package = amneziawgDefault.programs.nm-sidebar.package;
  nixos-module-basic = check "nm-sidebar-nixos-module-basic" (
    commonChecks basic
    // {
      "integration output is not installed" =
        !containsPackage basic.programs.nm-sidebar.package.integration basic.environment.systemPackages;
      "system D-Bus does not register integration" =
        !containsPackage basic.programs.nm-sidebar.package.integration basic.services.dbus.packages;
      "privileged service is not installed" =
        !containsPackage basic.programs.nm-sidebar.package.integration basic.systemd.packages;
      "no AmneziaWG authorization rule is added" =
        !lib.hasInfix "dev.relz.NmSidebar.manage-amneziawg" basic.security.polkit.extraConfig;
    }
  );
  nixos-module-amneziawg = check "nm-sidebar-nixos-module-amneziawg" (
    integrationChecks amneziawg
    // lib.mapAttrs' (label: value: lib.nameValuePair "default authorization: ${label}" value) (
      integrationChecks amneziawgDefault
    )
    // {
      "fallback follows the host resolver" =
        usesResolvconf amneziawgDefault.programs.nm-sidebar.package amneziawgDefault.networking.resolvconf.package;
      "resolved disables fallback" = resolvconfDisabled amneziawg.programs.nm-sidebar.package;
      "custom packages retain overrides and honor disabled userspace and resolvconf backends" =
        let
          package = custom.programs.nm-sidebar.package;
        in
        moduleAssertions custom
        && package.pname == "custom-sidebar"
        && !package.withUserspaceBackend
        && resolvconfDisabled package;
      "default authorized users are empty" =
        amneziawgDefault.programs.nm-sidebar.amneziawg.authorizedUsers == [ ];
      "empty authorized users add no rule" =
        !lib.hasInfix "dev.relz.NmSidebar.manage-amneziawg" amneziawgDefault.security.polkit.extraConfig;
      "authorization is scoped to the AmneziaWG action" =
        lib.hasInfix ''action.id == "dev.relz.NmSidebar.manage-amneziawg"'' amneziawg.security.polkit.extraConfig;
      "authorization checks the explicit user list" =
        lib.hasInfix "${builtins.toJSON authorizedUsers}.indexOf(subject.user) !== -1" amneziawg.security.polkit.extraConfig;
      "authorization requires an active local session" =
        lib.hasInfix "subject.local && subject.active" amneziawg.security.polkit.extraConfig;
      "matching sessions receive authorization" =
        lib.hasInfix "return polkit.Result.YES;" amneziawg.security.polkit.extraConfig;
    }
  );
}
