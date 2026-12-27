# Contributing

## Build and check

Install a C compiler, Meson, Ninja, pkg-config, and development headers for the
[required libraries](README.md#installation). The format check uses clang-format 22.

From the repository root:

```sh
meson setup build --prefix=/usr --libdir=lib --buildtype=debugoptimized  # first time only
ninja -C build clang-format-check
meson compile -C build
```

The [functional tests](#running-tests) use the build directly. To try the
sidebar on your desktop, install it and stop the old instance:

```sh
sudo meson install -C build
nm-sidebar --quit  # stop the old nm-sidebar-gui; “no running instance” is OK
```

Launch the updated sidebar as usual, or run `nm-sidebar --show`.

## Running tests

- [Functional tests](tests/functional/RUNNING.md) (default) run the
  [BDD scenarios](features/) with mock services.
- [Integration tests](tests/integration/RUNNING.md) exercise AmneziaWG
  tunnels and DNS in disposable VMs.

CI also runs [package smoke tests](tests/integration/RUNNING.md#native-packages).

## Issues and pull requests

- For a bug, include steps to reproduce, what you expected, and what happened.
  For display issues, name your compositor. Redact credentials from logs and
  example profiles.
- In a pull request, explain what changed and how you checked it. If the change
  affects behavior described in the [README](README.md), update it too.

See [AGENTS.md](AGENTS.md) for the source layout and packaging conventions.
