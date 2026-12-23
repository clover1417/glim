#!/bin/sh
# Starts the desktops given as arguments in a container, which has no login service and may not
# raise the priority of a compositor.
mkdir -p /run/dbus
mkdir -p -m 1777 /tmp/.X11-unix
dbus-daemon --system --fork
python3 -m dbusmock --system --template logind > /dev/null 2>&1 &
for desktop in kwin_wayland sway niri gnome-shell; do
    path=$(command -v $desktop) && setcap -r "$path" 2> /dev/null
done
useradd -m tester
chown -R tester build
exec runuser -u tester -- python3 tests/desktops/run.py build "$@"
