#!/bin/bash
# Packs Glim with every library it uses, for systems whose own are too old: linux.sh BUILD FOLDER
# It is made on Arch Linux and runs from /opt/glim on any x86-64 Linux with glibc.
set -euo pipefail
source=$(cd "$(dirname "$0")/.." && pwd)
build=$(realpath "$1")
mkdir -p "$2"
folder=$(realpath "$2")
home=/opt/glim
root=$folder/root$home
version=1.0.$(date +%Y%m%d)
rm -rf "$folder/root"
cmake --install "$build" --prefix "$root" > /dev/null
sed -i "s|^Exec=.*/bin/glim\"|Exec=\"$home/bin/glim\"|" "$root/share/applications/glim.desktop"

plugins=$(qmake6 -query QT_INSTALL_PLUGINS)
modules=$(qmake6 -query QT_INSTALL_QML)
for plugin in platforms/libqxcb.so platforms/libqwayland.so platforms/libqwayland-generic.so \
    platforms/libqoffscreen.so wayland-shell-integration/lib{xdg,layer}-shell.so \
    wayland-graphics-integration-client/libqt-plugin-wayland-egl.so \
    wayland-decoration-client/libadwaita.so wayland-decoration-client/libbradient.so \
    xcbglintegrations/libqxcb-{egl,glx}-integration.so tls/libqopensslbackend.so sqldrivers/libqsqlite.so \
    iconengines/libqsvgicon.so imageformats/libqsvg.so platforminputcontexts/libibusplatforminputcontextplugin.so \
    platformthemes/libqxdgdesktopportal.so kf6/kirigami/platform kf6/kwindowsystem; do
    [ -e "$plugins/$plugin" ] || continue
    mkdir -p "$root/plugins/$(dirname "$plugin")"
    cp -rL "$plugins/$plugin" "$root/plugins/$(dirname "$plugin")"
done
"$(qmake6 -query QT_INSTALL_LIBEXECS)/qmlimportscanner" -rootPath "$source/ui" "$source/tools/style" -importPath "$modules" |
    python3 -c 'import json, sys; print("\n".join({m["path"] for m in json.load(sys.stdin) if m.get("path")}))' |
    while read -r module; do
    [ -d "$module" ] || continue
    target=$root/qml/${module#"$modules"/}
    mkdir -p "$target"
    find "$module" -maxdepth 1 -type f -exec cp -L -t "$target" {} +
done
printf '[Paths]\nPrefix=..\nPlugins=plugins\nQmlImports=qml\n' > "$root/bin/qt.conf"

mkdir -p "$root/lib"
find "$root" -type f \( -name '*.so*' -o -path '*/bin/glim*' \) -print0 | xargs -0 ldd 2> /dev/null |
    awk '$2 == "=>" && $3 ~ /^\// { print $3 }' | sort -u | xargs cp -L -t "$root/lib"
cp -L /lib64/ld-linux-x86-64.so.2 "$root/lib"
# A library with a search path of its own would look in the folders of the system.
find "$root" -type f -name '*.so*' ! -name 'ld-linux*' -exec patchelf --remove-rpath {} +
# The program names its own loader, so that it stays the program for desktops that ask who it is.
for program in "$root"/bin/glim*; do
    patchelf --set-interpreter "$home/lib/ld-linux-x86-64.so.2" --force-rpath --set-rpath "$home/lib" "$program"
done
mkdir -p "$folder/root/usr/bin" "$folder/root/usr/share/applications" \
    "$folder/root/usr/share/icons/hicolor/scalable/apps" "$folder/root/usr/share/icons/hicolor/symbolic/apps"
ln -s "$home/bin/glim" "$folder/root/usr/bin/glim"
mv "$root/share/applications/glim.desktop" "$folder/root/usr/share/applications"
mv "$root/share/icons/hicolor/scalable/apps/glim.svg" "$folder/root/usr/share/icons/hicolor/scalable/apps"
mv "$root/share/icons/hicolor/symbolic/apps/glim-symbolic.svg" "$folder/root/usr/share/icons/hicolor/symbolic/apps"
rm -r "$root/share/applications" "$root/share/icons"

tar --owner=0 --group=0 -C "$folder/root" -cJf "$folder/glim-linux-x86_64.tar.xz" opt usr
mkdir -p "$folder/control"
cat > "$folder/control/control" <<END
Package: glim
Version: $version
Architecture: amd64
Maintainer: Glim <glim@localhost>
Installed-Size: $(du -sk "$folder/root" | cut -f1)
Section: education
Priority: optional
Description: English to Vietnamese screen dictionary
 Point at a word in any application and hold Alt.
END
tar --owner=0 --group=0 -C "$folder/control" -czf "$folder/control.tar.gz" control
printf '2.0\n' > "$folder/debian-binary"
mv "$folder/glim-linux-x86_64.tar.xz" "$folder/data.tar.xz"
rm -f "$folder/glim_amd64.deb"
(cd "$folder" && ar rc glim_amd64.deb debian-binary control.tar.gz data.tar.xz)
mv "$folder/data.tar.xz" "$folder/glim-linux-x86_64.tar.xz"
rm -r "$folder/control" "$folder/control.tar.gz" "$folder/debian-binary"
du -sh "$folder/root" "$folder"/glim*
