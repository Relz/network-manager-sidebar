# Running functional tests

Run as a regular user from the repository root. The tests use `pytest-bdd` to
run the Gherkin scenarios in [features/](../../features/).

## Setup

Use Python 3.10+ with `venv` and `pip` to install the [test dependencies](requirements.txt):

```sh
python3 -m venv --system-site-packages build/bdd-venv
build/bdd-venv/bin/python -m pip install -r tests/functional/requirements.txt
```

## Validation

[Specification checks](../../features/README.md) need only the Python setup above:

```sh
build/bdd-venv/bin/python -m pytest --collect-only -q tests/functional/specs.py
```

## Headless Wayland tests

Install Sway, `dbus-daemon`, AT-SPI, a font (e.g. DejaVu Sans), and the system
Python packages `dbus-python` and `python-dbusmock`. `grim` enables failure
screenshots. Tests use private D-Bus mocks; no sidebar install or VPN plugins needed.

The default build skips both test drivers.

```sh
# Build after Meson setup or changes to native code or build rules.
meson compile -C build nm-sidebar nm-sidebar-gui nm-sidebar-bdd nm-sidebar-awg-bdd

# Full suite: verify each scenario and example passes exactly once, with no skips.
build/bdd-venv/bin/python -m pytest tests/functional --require-all-scenarios
```

Focused runs (omit `--require-all-scenarios`):

```sh
build/bdd-venv/bin/python -m pytest tests/functional/test_wired.py
build/bdd-venv/bin/python -m pytest tests/functional -m critical
build/bdd-venv/bin/python -m pytest tests/functional -m 'CP_01 or AWG_03'
```

For custom builds, set `NM_SIDEBAR_BUILD_DIR` to the `meson compile -C` path.
CI uploads logs and screenshots from `build/bdd-results/` with a JUnit report
as `bdd-results`.
