#!/bin/sh
# Tests a build or an installed Glim on desktops in a container: inside.sh FOLDER DESKTOP...
# A container has no login service and may not raise the priority of a compositor.
mkdir -p /run/dbus
mkdir -p -m 1777 /tmp/.X11-unix
dbus-daemon --system --fork
python3 -m dbusmock --system --template logind > /dev/null 2>&1 &
for desktop in kwin_wayland sway niri gnome-shell labwc cosmic-comp; do
    path=$(command -v $desktop) && setcap -r "$path" 2> /dev/null
done
useradd -m tester
mkdir -p pictures
chown -R tester pictures
[ ! -e "$1/CMakeCache.txt" ] || chown -R tester "$1"
exec runuser -u tester -- python3 tests/desktops/run.py "$@"
