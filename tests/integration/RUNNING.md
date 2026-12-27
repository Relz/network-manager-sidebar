# Running system integration tests

**Run the integration test suite only in a fresh, disposable VM.**
Tests may create TUN interfaces and temporarily stop `systemd-resolved`.

## Automated NixOS VM

From the repository root on Linux with Nix and KVM:

```sh
nix-build nix/integration-test.nix --no-out-link
```

## Native packages

| `PACKAGER` | Build environment | Smoke `DISTRO` | VM `DISTRO` |
| --- | --- | --- | --- |
| `deb` | Debian 13 | `debian`, `ubuntu` (26.04) | `ubuntu` |
| `rpm` | Fedora 44 | `fedora`, `almalinux` (10) | `fedora` |
| `archlinux` | Arch Linux | `arch` | `arch` |
| `apk` | Alpine 3.23 (musl) | `alpine` | — |

Build and [smoke-test](smoke.sh) on x86-64 Linux with Docker BuildKit.
Use a fresh output directory per package:

```sh
packages=$(mktemp -d)
docker build -f packaging/Dockerfile --build-arg PACKAGER=deb --output "$packages" .
docker build -f tests/integration/Dockerfile --build-context packages="$packages" \
  --build-arg DISTRO=debian --target smoke .
```

With KVM, reuse the package for the [VM test](Dockerfile):

```sh
docker build -f tests/integration/Dockerfile --build-context packages="$packages" \
  --build-arg DISTRO=ubuntu --target vm -t nm-sidebar-vm .
docker run --rm --network=none --device=/dev/kvm nm-sidebar-vm
```

## Manual VM setup

- Install the package under test in a systemd VM.
- Enable system D-Bus, polkit, NetworkManager and `systemd-resolved` (no `resolvconf` fallback).
- Install [AmneziaWG tools and firewall utilities](../../README.md#amneziawg)
  and `amneziawg-go`. Enable TUN without the AmneziaWG kernel module.
- Install Python 3.10+ with `venv`, `dbus-send`, `busctl`, `resolvectl` and `systemd-detect-virt`.
- Start with the AmneziaWG service inactive, `nobody` unauthorized, no profiles
  or sessions and no `first` or `second` interfaces.

Run tests serially as root from a trusted checkout **inside the guest**:

```sh
python3 -m venv build/integration-venv
build/integration-venv/bin/python -m pip install -r tests/integration/requirements.txt
build/integration-venv/bin/python -m pytest -v tests/integration --disposable-vm
```

For systemd activation, set `NM_SIDEBAR_AWG_UNIT` to the service unit name.
Use `-k userspace` for the tunnel test alone. `--collect-only` is safe on the host.
