#!/bin/bash
# A missing required session is a test failure. Choose only suites this image supplies.
set -euo pipefail
common='xfce mate lxqt i3 icewm fluxbox sway'
debian="$common cinnamon awesome bspwm herbstluftwm"
case "$1" in
    arch) sessions="$debian kde gnome niri labwc cosmic" ;;
    debian|ubuntu) sessions="$debian kde gnome labwc" ;;
    fedora) sessions="$common cinnamon bspwm herbstluftwm kde gnome niri labwc cosmic" ;;
    opensuse) sessions="$common kde gnome niri" ;;
    leap) sessions="$common kde gnome" ;;
    mint|ubuntu-24.04) sessions="$debian plasma-x11 gnome" ;;
    debian-12) sessions="$debian plasma-x11" ;;
    *) exit 2 ;;
esac
read -ra desktops <<< "${3:-$sessions}"
(( ${#desktops[@]} ))
docker exec system sh tests/desktops/inside.sh "$2" "${desktops[@]}"
