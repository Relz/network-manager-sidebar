"""D-Bus transport for the unprivileged AmneziaWG operation driver."""

import subprocess
import time
from pathlib import Path

import dbus

BUS_NAME = MAIN_IFACE = "dev.relz.NmSidebar.AmneziaWG"
MAIN_OBJ = "/dev/relz/NmSidebar/AmneziaWG"
SYSTEM_BUS = True
CAPABILITIES = 1 | 2  # HELPER and AWG_QUICK


def load(mock, parameters):
    mock.helper = parameters["Helper"]


def run(helper, verb, name="", config=b""):
    return subprocess.run(
        [helper, verb, name],
        input=config,
        cwd=Path.home(),
        capture_output=True,
        timeout=5,
        check=False,
    )


@dbus.service.method(MAIN_IFACE, in_signature="", out_signature="uua(su)b")
def ListProfiles(self):
    report = run(self.helper, "list-profiles")
    report.check_returncode()
    header, *records = report.stdout.decode().splitlines()
    magic, version, count, complete = header.split("\t")
    assert magic == "NM-SIDEBAR-AWG-PROFILES" and version == "1"
    assert int(count) == len(records)
    profiles = []
    for record in records:
        status, name = record.split("\t")
        profiles.append((name, int(status)))
    return report.returncode, CAPABILITIES, profiles, complete == "1"


@dbus.service.method(MAIN_IFACE, in_signature="ssay", out_signature="u")
def Execute(self, verb, name, config):
    home = Path.home()
    # The next Gherkin step supplies success or the injected failure. Hold
    # this request until then, so no test depends on the speed of a subprocess.
    hold = home / "hold"
    if hold.exists():
        (home / "request").write_text(f"{verb} {name}")
        deadline = time.monotonic() + 8
        while hold.exists():
            if time.monotonic() > deadline:
                raise RuntimeError("No reply supplied for AmneziaWG operation")
            time.sleep(0.01)
    result = run(self.helper, verb, name, bytes(config))
    self.log(f"{verb} {name}: {result.returncode} {result.stderr.decode()}")
    with (home / "trace").open("ab") as stream:
        stream.write(result.stderr)
        stream.write(f"result {verb} {name} {result.returncode}\n".encode())
    return result.returncode
