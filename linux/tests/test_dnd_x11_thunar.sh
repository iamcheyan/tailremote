#!/bin/sh
# Usage: xvfb-run -a -s '-screen 0 800x600x24' env TAILREMOTE_TEST_X11=1 \
#   sh linux/tests/test_dnd_x11_thunar.sh /absolute/path/to/test_dnd_x11
# Private HOME/XDG must be established BEFORE the private bus is launched:
# D-Bus activated helpers inherit the bus environment, not the Thunar one.
set -eu
: "${DISPLAY:?Run inside disposable xvfb-run}"
: "${TAILREMOTE_TEST_X11:?Explicitly opt in to the disposable X11 fixture}"
binary=${1:?Supply the test_dnd_x11 executable}
if [ "${2:-}" != --inside ]; then
    work=$(mktemp -d /tmp/tailremote-thunar-test.XXXXXX)
    trap 'rm -rf "$work"' EXIT HUP INT TERM
    mkdir -m700 "$work/home" "$work/destination" "$work/runtime" \
        "$work/config" "$work/cache" "$work/data"
    export HOME="$work/home" XDG_CONFIG_HOME="$work/config"
    export XDG_CACHE_HOME="$work/cache" XDG_DATA_HOME="$work/data"
    export XDG_RUNTIME_DIR="$work/runtime"
    export GIO_USE_VFS=local GIO_USE_VOLUME_MONITOR=unix GTK_USE_PORTAL=0 NO_AT_BRIDGE=1
    export TAILREMOTE_BACKEND=x11
    mkdir "$work/config/xdg-desktop-portal" "$work/services"
    printf '[preferred]\ndefault=none\n' > "$work/config/xdg-desktop-portal/portals.conf"
    # Limit activation to the one settings daemon this fixture needs. Do not
    # start portals, account daemons or FUSE mounts while testing local files.
    cp /usr/share/dbus-1/services/org.xfce.Xfconf.service "$work/services/"
    printf '%s\n' '<!DOCTYPE busconfig PUBLIC "-//freedesktop//DTD D-Bus Bus Configuration 1.0//EN" "http://www.freedesktop.org/standards/dbus/1.0/busconfig.dtd">' \
        "<busconfig><type>session</type><listen>unix:tmpdir=$work/runtime</listen><auth>EXTERNAL</auth><servicedir>$work/services</servicedir><policy context=\"default\"><allow send_destination=\"*\"/><allow receive_sender=\"*\"/><allow own=\"*\"/></policy></busconfig>" \
        > "$work/dbus.conf"
    dbus-run-session --config-file="$work/dbus.conf" -- sh "$0" "$binary" --inside "$work"
    exit $?
fi
: "${DBUS_SESSION_BUS_ADDRESS:?Private D-Bus session required}"
work=${3:?Missing private fixture directory}
pid=
cleanup() {
    if [ -n "$pid" ]; then kill "$pid" 2>/dev/null || true; wait "$pid" 2>/dev/null || true; fi
}
trap cleanup EXIT HUP INT TERM
# Exercise spaces, percent, '#', shell metacharacters, Unicode and a newline.
name='file % # ; 日本語
second-line.txt'
printf 'Isolated TailRemote XDND test\n' > "$work/$name"
thunar "$work/destination" > "$work/thunar.log" 2>&1 &
pid=$!
sleep 3
"$binary" --probe
"$binary" --send "$work/$name"
i=0
while [ ! -f "$work/destination/$name" ] && [ "$i" -lt 40 ]; do
    sleep .1
    i=$((i + 1))
done
cmp "$work/$name" "$work/destination/$name"
printf 'PASS: Thunar copied file through XDND with exact name and contents\n'
