"""Only disposable guests may run tests that change real tunnels and DNS."""

import os
import subprocess

import pytest


def pytest_addoption(parser):
    parser.addoption(
        "--disposable-vm",
        action="store_true",
        help="Allow system tests to change tunnels and DNS in a fresh, disposable VM",
    )


@pytest.fixture(scope="session", autouse=True)
def disposable_vm(pytestconfig):
    if not pytestconfig.getoption("--disposable-vm") or os.geteuid() != 0:
        pytest.fail("System tests require root and --disposable-vm inside a fresh test VM")
    if subprocess.run(["systemd-detect-virt", "--vm", "--quiet"], timeout=5).returncode:
        pytest.fail("Refusing to change tunnels or DNS outside a virtual machine")
