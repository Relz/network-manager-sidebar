#!/bin/sh
set -eu
export LC_ALL=C

nm-sidebar --help
command -v nm-connection-editor
test -s /usr/share/nm-sidebar/nm-sidebar.css
test -s /usr/share/polkit-1/actions/dev.relz.NmSidebar.amneziawg.policy
test -s /usr/share/dbus-1/system.d/dev.relz.NmSidebar.AmneziaWG.conf
grep -Fx 'Exec=/usr/libexec/nm-sidebar/nm-sidebar-awg-service' \
    /usr/share/dbus-1/system-services/dev.relz.NmSidebar.AmneziaWG.service

# The CLI deliberately avoids GTK and libnm. Also check every installed
# executable for missing libraries and symbols without opening a display.
set -- -r
if [ -f /etc/alpine-release ]; then
    set --  # musl's ldd performs relocations without -r
fi
for name in nm-sidebar-gui nm-sidebar-awg-service nm-sidebar-awg-helper; do
    binary="/usr/libexec/nm-sidebar/$name"
    test -x "$binary"
    ldd "$@" "$binary" > /tmp/ldd.log 2>&1 || { cat /tmp/ldd.log; exit 1; }
    if grep -E 'not found|undefined symbol|Error relocating' /tmp/ldd.log; then
        echo "Unresolved dependencies in $binary" >&2
        exit 1
    fi
done
