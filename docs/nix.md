# Nix reference

See the [README](../README.md#nix) for installation and NixOS setup.

## Setup

Enable flake commands in `~/.config/nix/nix.conf` if necessary:

```ini
experimental-features = nix-command flakes
```

Without flakes, build with `nix-build` and run `./result/bin/nm-sidebar`; on NixOS, import `./nix/module.nix` from a checkout.

Use an account with NetworkManager permissions and run a polkit authentication agent if needed. Non-NixOS systems may need [nixGL](https://github.com/nix-community/nixGL) for GPU drivers.

## VPN plugins

Install NetworkManager VPN plugins on the host.

- **NixOS:** Use `networking.networkmanager.plugins`, e.g. `[ pkgs.networkmanager-openvpn ]`.
- **Other distributions:** To import, create, or edit VPN profiles, install the host's `nm-connection-editor` and matching plugin editors. The bundled editor supports WireGuard.

If discovery fails, quit the sidebar and export `NM_VPN_PLUGIN_DIR` pointing to the directory containing `*.name` files before restarting or entering the development shell.

## NixOS

In your system's `flake.nix`, add the `nm-sidebar` input and pass `inputs` to modules through `specialArgs`. Keep your existing nixpkgs input, host name, and architecture:

```nix
{
  inputs.nixpkgs.url = "github:NixOS/nixpkgs/nixos-unstable";
  inputs.nm-sidebar.url = "github:Relz/network-manager-sidebar";

  outputs = inputs@{ nixpkgs, ... }: {
    nixosConfigurations.YOUR_HOST = nixpkgs.lib.nixosSystem {
      system = "x86_64-linux";
      specialArgs = { inherit inputs; };
      modules = [ ./configuration.nix ];
    };
  };
}
```

Add the [README's module import and enable options](../README.md#nixos) to `configuration.nix`. Rebuild from the directory containing your system's `flake.nix`, replacing `YOUR_HOST` with your configuration name:

```sh
sudo nixos-rebuild switch --flake .#YOUR_HOST
```

The package includes the desktop launcher, icon, and [systemd user service](../README.md#systemd-user-service). The user service is opt-in and runs independently of the privileged AmneziaWG service.

## AmneziaWG

With the [NixOS module](../README.md#nixos), add and rebuild:

```nix
programs.nm-sidebar.amneziawg = {
  enable = true;
  authorizedUsers = [ "YOUR_USER" ];
};

# For profiles with DNS=:
services.resolved.enable = true;
networking.networkmanager.dns = "systemd-resolved";
```

The module registers an on-demand privileged D-Bus service using the root-owned system Nix store. Its polkit rule grants access only to listed users in active local sessions. An empty list adds no rule.

The package includes AmneziaWG tools and an `amneziawg-go` fallback. Set `programs.nm-sidebar.amneziawg.userspaceBackend = false;` to use an independently configured compatible kernel module; the module does not install one. Active userspace tunnels survive the service's idle exit and restart.

Profiles with `DNS=` use `systemd-resolved` first when it is running. The module follows the host's DNS configuration automatically: it includes `networking.resolvconf.package` as a fallback only when `networking.resolvconf.enable` is true. If no backend is available during preparation, switching fails before any existing tunnel is disconnected. Disconnect tunnels before changing the host's resolver so the original backend can clean up their DNS settings.

### Other systemd distributions

Plain `nix run` and user profiles provide the NetworkManager features. Privileged activation requires a root-owned multi-user Nix store and host registration by an administrator.

By default, profiles with `DNS=` require `systemd-resolved`. If it is inactive, switching to one fails without disconnecting the current tunnel.

1. From a trusted, root-controlled checkout, run `nix build '.#default^integration' --print-out-paths`.

   Enable the fallback **only if a compatible version of `openresolv` already manages DNS**. If NetworkManager writes `/etc/resolv.conf` directly, `openresolv` may reject it after the current tunnel disconnects.

   ```sh
   nix-build -E '
     let pkgs = import ./nix/nixpkgs.nix {};
     in ((import ./default.nix {}).override { resolvconfPackage = pkgs.openresolv; }).integration
   '
   ```

   Keep `result-integration` in place as a GC root.

2. Install these files from the verified store output as root-owned `0644` files, adapting the host directories if necessary:

   | File in `integration` | Host directory |
   | --- | --- |
   | `lib/systemd/system/nm-sidebar-amneziawg.service` | `/etc/systemd/system/` |
   | `share/dbus-1/system-services/dev.relz.NmSidebar.AmneziaWG.service` | `/usr/share/dbus-1/system-services/` |
   | `share/dbus-1/system.d/dev.relz.NmSidebar.AmneziaWG.conf` | `/etc/dbus-1/system.d/` |
   | `share/polkit-1/actions/dev.relz.NmSidebar.amneziawg.policy` | `/usr/share/polkit-1/actions/` |

3. Run `systemctl daemon-reload`, reload the system bus configuration, and add the [polkit rule](../README.md#amneziawg). D-Bus starts the unit on demand. Update the files and GC root together on upgrades.

## Development

Enter `nix develop` (or `nix-shell`) for build dependencies and the GTK environment. Run these commands inside the shell; no installation is needed:

```sh
meson setup build-nix --prefix=/usr --libdir=lib --buildtype=debugoptimized  # Once
meson compile -C build-nix
./build-nix/nm-sidebar --help

# Wayland smoke test: make sure no other sidebar instance is running.
./build-nix/nm-sidebar --show
./build-nix/nm-sidebar --quit
```

For the same smoke test after `nix build`, use `./result/bin/nm-sidebar`. The development GUI uses the installed, authorized AmneziaWG service.

For headless testing, follow the [functional test setup](../tests/functional/RUNNING.md) to install the additional dependencies and create `build/bdd-venv`. Point the tests at the `build-nix` binaries:

```sh
meson compile -C build-nix nm-sidebar nm-sidebar-gui nm-sidebar-bdd nm-sidebar-awg-bdd
NM_SIDEBAR_BUILD_DIR=build-nix build/bdd-venv/bin/python -m pytest tests/functional --require-all-scenarios
```

Add new source files to Git so local flake commands include them. `nix-build` and `nix-shell` share the flake's nixpkgs pin. To update it, run `nix flake update` and commit `flake.lock`.

## Packaging notes

- Nix reads the project version from [`meson.build`](../meson.build).
- `out` contains the application, helpers, and tool dependencies; `integration` contains the AmneziaWG systemd unit and D-Bus/polkit registration. The module installs it when enabled. Only the GUI is GTK-wrapped and includes the Adwaita icon search path; the CLI remains GLib-only.
- The NixOS module applies the userspace backend and host resolver settings to `programs.nm-sidebar.package`, including overrides made with `overrideAttrs`. With AmneziaWG enabled, custom packages must expose the resulting `withUserspaceBackend` and `resolvconfPackage` values and provide the `integration` output.
- `package.nix` is the shared `callPackage` definition; `default.nix` and `shell.nix` accept `pkgs`. Tool paths and subprocess `PATH` are fixed at build time via the `awg-*` Meson options. Profiles and keys stay in protected system directories.
- ARMv7 disables `rdma-core` man pages and omits `nixfmt` to avoid unbuildable GHC dependencies at the locked revision. Other supported platforms provide `nix fmt`.

## Validation

```sh
nix flake check --no-build --all-systems  # Evaluate all four platforms
nix flake check                         # Build package and module checks
nix develop --command true              # Realize the development shell
nix-build nix/integration-test.nix --no-out-link  # System integration tests (KVM)
```

`nix build` checks VPN plugin discovery, editor selection, CLI behavior, and installed files. Flake checks cover standalone and NixOS resolver settings, module installation, package overrides, and authorization. Other architectures require a compatible builder or emulation.

The [NixOS VM test](../nix/integration-test.nix) installs the module and runs the
[shared pytest suite](../tests/integration/RUNNING.md) against the guest's system
bus, userspace tunnels and DNS resolver.
