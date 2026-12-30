#!/bin/sh
# Install build dependencies (libraries), test desktops (desktops), both (build) or packaging tools and libraries (portable).
set -e
. /etc/os-release
case " $ID $ID_LIKE " in
*" arch "*)
    libraries="python gcc cmake ninja ccache pkgconf wayland wayland-protocols qt6-base qt6-declarative qt6-svg qt6-wayland
        kglobalaccel kguiaddons kstatusnotifieritem kirigami qqc2-desktop-style layer-shell-qt tesseract
        tesseract-data-eng libxcb xcb-util-keysyms xcb-util-wm libxkbcommon"
    portable="patchelf breeze-icons noto-fonts licenses"
    install="pacman -Syu --noconfirm --needed"
    if [ "$1" = portable ]; then
        # The minimal Arch image omits /usr/share/doc, breaking links under /usr/share/licenses.
        conf=$(mktemp)
        trap 'rm -f "$conf"' EXIT
        sed '/^[[:space:]]*NoExtract[[:space:]]*=/d' /etc/pacman.conf > "$conf"
        install="$install --config $conf"
    fi
    desktops="python python-dbusmock noto-fonts ttf-dejavu dbus mesa xorg-server-xvfb xorg-xwayland
        xfwm4 cinnamon marco mate-settings-daemon openbox i3-wm awesome bspwm icewm fluxbox herbstluftwm
        kwin kdialog ffmpeg gnome-shell sway niri hyprland xwayland-satellite labwc cosmic-comp"
    ;;
*" debian "* | *" ubuntu "*)
    export DEBIAN_FRONTEND=noninteractive
    libraries="python3 git ca-certificates g++ cmake ninja-build ccache pkg-config libwayland-dev libwayland-bin
        qt6-base-dev qt6-declarative-dev qt6-wayland qt6-declarative-dev-tools libqt6sql6-sqlite
        libkf6globalaccel-dev libkf6guiaddons-dev libkf6statusnotifieritem-dev libkirigami-dev
        liblayershellqtinterface-dev libtesseract-dev libxcb-xinput-dev libxcb-keysyms1-dev
        libxcb-xtest0-dev libxkbcommon-dev qml6-module-qttest qml6-module-org-kde-kirigami qml6-module-org-kde-desktop
        qml6-module-qtquick-dialogs qml6-module-qtquick-controls qml6-module-qtquick-layouts"
    portable="patchelf xz-utils"
    desktops="python3 python3-dbusmock fonts-dejavu-core fonts-noto-core dbus dbus-x11 libgl1-mesa-dri xvfb xwayland libcap2-bin
        libglib2.0-bin xfwm4 cinnamon marco mate-settings-daemon openbox i3-wm awesome bspwm icewm fluxbox herbstluftwm
        kwin-wayland kwin-common gnome-shell sway"
    install="apt-get install -y --no-install-recommends"
    apt-get update
    # Older releases ship the SVG plugins with the library.
    ! apt-cache show qt6-svg-plugins > /dev/null 2>&1 || libraries="$libraries qt6-svg-plugins"
    # The X11 session of Plasma, where it still exists.
    ! apt-cache show kwin-x11 > /dev/null 2>&1 || desktops="$desktops kwin-x11"
    ! apt-cache show labwc > /dev/null 2>&1 || desktops="$desktops labwc"
    ;;
*" fedora "*)
    libraries="python3 git gcc-c++ cmake ninja-build ccache pkgconf-pkg-config wayland-devel qt6-qtbase-devel
        qt6-qtdeclarative-devel qt6-qtsvg qt6-qtwayland kf6-kglobalaccel-devel kf6-kguiaddons-devel
        kf6-kstatusnotifieritem-devel kf6-kirigami-devel kf6-qqc2-desktop-style
        layer-shell-qt-devel tesseract-devel libxcb-devel xcb-util-keysyms-devel libxkbcommon-devel"
    desktops="python3 python3-dbusmock dejavu-serif-fonts google-noto-sans-fonts dbus-daemon mesa-dri-drivers
        xorg-x11-server-Xvfb xorg-x11-server-Xwayland libcap
        xfwm4 cinnamon cinnamon-settings-daemon gcr3 marco mate-settings-daemon openbox i3 bspwm icewm fluxbox herbstluftwm
        kwin gnome-shell sway niri xwayland-satellite labwc cosmic-comp"
    install="dnf install -y --setopt=install_weak_deps=False"
    ;;
*" opensuse"*)
    libraries="python3 git gcc-c++ cmake ninja ccache pkgconf gzip tar wayland-devel qt6-base-devel qt6-declarative-devel
        libQt6Svg6 qt6-wayland qt6-declarative-tools qt6-sql-sqlite kf6-kglobalaccel-devel kf6-kguiaddons-devel
        kf6-kstatusnotifieritem-devel kf6-kirigami-devel kf6-qqc2-desktop-style
        layer-shell-qt6-devel tesseract-ocr-devel libxcb-devel xcb-util-keysyms-devel libxkbcommon-devel
        libcurl-devel"
    desktops="python3 python3-python-dbusmock dejavu-fonts google-noto-sans-fonts dbus-1-daemon Mesa-dri xorg-x11-server-Xvfb
        xwayland libcap-progs xfwm4 marco marco-themes mate-settings-daemon openbox i3 icewm fluxbox kwin6 gnome-shell sway niri
        xwayland-satellite"
    install="zypper --non-interactive install --no-recommends"
    ;;
*)
    echo "No package list for $ID" >&2
    exit 1
    ;;
esac
case "$1" in
libraries) desktops= ;;
portable) desktops=${portable:?Use the portable build image for this architecture} ;;
desktops) libraries= ;;
esac
$install $libraries $desktops
if [ -n "${conf:-}" ]; then
    find /usr/share/licenses -xtype l -print0 | xargs -0r pacman -Qoq | sort -u |
        xargs -r pacman --config "$conf" -S --noconfirm
fi
