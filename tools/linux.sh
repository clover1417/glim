#!/bin/bash
# Packs Glim and its libraries: linux.sh [--build] BUILD FOLDER
# Build natively. The executable, its glibc loader and the Qt plugins must share the same ABI.
set -euo pipefail
source=$(cd "$(dirname "$0")/.." && pwd)
if [ "$1" = --build ]; then
    shift
    flags=()
    if [ "$(uname -m)" = x86_64 ]; then
        flags=(-DCMAKE_C_FLAGS=-march=x86-64 -DCMAKE_CXX_FLAGS=-march=x86-64)
    fi
    cmake -S "$source" -B "$1" -G Ninja -DCMAKE_BUILD_TYPE=Release "${flags[@]}"
    cmake --build "$1"
fi
build=$(realpath "$1")
mkdir -p "$2"
folder=$(realpath "$2")
home=/opt/glim
workspace=$(mktemp -d "$folder/.glim-XXXXXXXX")
trap 'rm -rf "$workspace"' EXIT
root=$workspace/root$home
version=$(sed -n 's/^CMAKE_PROJECT_VERSION:STATIC=//p' "$build/CMakeCache.txt")
test -n "$version"
loader=$(patchelf --print-interpreter "$build/glim")
test -x "$loader"
arch=$(uname -m)
case "${loader##*/}" in
    ld-linux-x86-64.so.*) arch=x86_64; deb=amd64 ;;
    ld-linux-aarch64.so.*) arch=aarch64; deb=arm64 ;;
    ld-linux-armhf.so.*) arch=armhf; deb=armhf ;;
    ld-linux-riscv64-lp64d.so.*) arch=riscv64; deb=riscv64 ;;
    ld-linux.so.2) arch=i686; deb=i386 ;;
    ld-linux*|ld64*) deb=$(dpkg --print-architecture 2>/dev/null || :) ;;
    *) echo "The portable bundle requires glibc: $loader" >&2; exit 1 ;;
esac
# Optional SIMD implementations can raise "ISA used". Only "ISA needed" sets the floor.
check_baseline() {
    [ "$arch" = x86_64 ] || return 0
    local notes
    notes=$(LC_ALL=C readelf -n "$@")
    if awk '/^File: / { file = $0 }
            /x86 ISA needed:.*x86-64-v[2-9]/ {print file, $0; bad = 1}
            END {exit !bad}' <<< "$notes" >&2; then
        echo "Requires a newer CPU than baseline x86-64. Rebuild with make portable." >&2
        exit 1
    fi
}
check_baseline "$build/glim" "$loader"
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
if [ ! -e "$root/plugins/iconengines/libqsvgicon.so" ]; then
    echo 'Install the Qt SVG plugins. Without them Glim has no icon.' >&2
    exit 1
fi
"$(qmake6 -query QT_INSTALL_LIBEXECS)/qmlimportscanner" -rootPath "$source/ui" "$source/tools/style" -importPath "$modules" |
    python3 -c 'import json, sys; print("\n".join({m["path"] for m in json.load(sys.stdin) if m.get("type") == "module" and m.get("path")}))' |
    while read -r module; do
    [ -d "$module" ] || continue
    target=$root/qml/${module#"$modules"/}
    mkdir -p "$target"
    cp -rL "$module/." "$target"
done
printf '[Paths]\nPrefix=..\nPlugins=plugins\nQmlImports=qml\n' > "$root/bin/qt.conf"

cmake -P "$source/tools/leptonica.cmake" "$build"
lept=$build/glim-lept
mkdir -p "$root/lib"
# Resolve against the generic libraries even on a CPU with glibc-hwcaps overlays.
mapfile -d '' binaries < <(find "$root" -type f \( -name '*.so*' -o -path '*/bin/glim*' \) -print0)
libraries=$workspace/libraries
for binary in "${binaries[@]}"; do
    "$loader" --glibc-hwcaps-mask '' --library-path "$lept/lib" --list "$binary"
done | awk '$2 == "=>" && $3 ~ /^\// && !seen[$1]++ { print $3 }' > "$libraries"
grep -Fxq "$lept/lib/libleptonica.so.6" "$libraries"
if grep -E '/lib(jbig|tiff)[^/]*\.so' "$libraries" >&2; then
    echo "Unexpected document decoder in the OCR runtime" >&2
    exit 1
fi
xargs -d '\n' cp -L -t "$root/lib" < "$libraries"
python3 "$source/tools/check_index.py" "$root/share/glim" --installed
licenses=$root/share/licenses
mkdir -p "$licenses"
cp -r "$lept/share/licenses/leptonica" "$licenses/"
{
    grep -Fvx "$lept/lib/libleptonica.so.6" "$libraries"
    echo "$loader"
    find "$root/plugins" -type f -printf "$plugins/%P\n"
    find "$root/qml" -type f -name '*.so' -printf "$modules/%P\n"
} | xargs realpath -e | sort -u > "$workspace/files"
if command -v pacman >/dev/null; then
    xargs pacman -Qoq < "$workspace/files" | sort -u > "$workspace/packages"
    xargs pacman -Q < "$workspace/packages" > "$licenses/Arch.txt"
    python3 "$source/tools/sources.py" arch "$licenses/Arch.txt" "$root/share/glim/THIRD-PARTY.json" \
        --leptonica "$lept/source.json"
    cp -rL /usr/share/licenses/spdx "$licenses/"
    while read -r package; do
        path=/usr/share/licenses/$package
        if [ -d "$path" ]; then cp -rL "$path" "$licenses/"; fi
    done < "$workspace/packages"
elif [ -s /var/lib/dpkg/status ]; then
    xargs dpkg-query -S < "$workspace/files" | cut -d: -f1 | sort -u > "$workspace/packages"
    xargs dpkg-query -W < "$workspace/packages" > "$licenses/Debian.txt"
    python3 "$source/tools/sources.py" debian "$licenses/Debian.txt" "$root/share/glim/THIRD-PARTY.json" \
        --leptonica "$lept/source.json"
    cp -rL /usr/share/common-licenses "$licenses"
    while read -r package; do
        cp -L "/usr/share/doc/$package/copyright" "$licenses/$package.copyright"
    done < "$workspace/packages"
else
    echo "Package database required for runtime notices" >&2
    exit 1
fi
cp -L "$loader" "$root/lib"
# A library with a search path of its own would look in the folders of the system.
find "$root" -type f -name '*.so*' ! -name "${loader##*/}" -exec patchelf --remove-rpath {} +
# The program names its own loader, so that it stays the program for desktops that ask who it is.
for program in "$root"/bin/glim*; do
    patchelf --set-interpreter "$home/lib/${loader##*/}" --force-rpath --set-rpath "$home/lib" "$program"
done
check_baseline "${binaries[@]}" "$root"/lib/*
mkdir -p "$workspace/root/usr/bin" "$workspace/root/usr/share/applications" \
    "$workspace/root/usr/share/icons/hicolor/scalable/apps" "$workspace/root/usr/share/icons/hicolor/symbolic/apps"
ln -s "$home/bin/glim" "$workspace/root/usr/bin/glim-dict"
mv "$root/share/applications/glim.desktop" "$workspace/root/usr/share/applications"
mv "$root/share/icons/hicolor/scalable/apps/"glim*.svg "$workspace/root/usr/share/icons/hicolor/scalable/apps"
mv "$root/share/icons/hicolor/symbolic/apps/glim-symbolic.svg" "$workspace/root/usr/share/icons/hicolor/symbolic/apps"
rm -r "$root/share/applications" "$root/share/icons"

XZ_DEFAULTS=${XZ_DEFAULTS:--T2} tar --owner=0 --group=0 -C "$workspace/root" -cJf "$workspace/data.tar.xz" opt usr
if [ -n "$deb" ]; then
    mkdir "$workspace/control"
    cat > "$workspace/control/control" <<END
Package: glim-dict
Version: $version
Architecture: $deb
Maintainer: Glim <205713029+clover1417@users.noreply.github.com>
Homepage: https://github.com/clover1417/glim
Installed-Size: $(du -sk "$workspace/root" | cut -f1)
Section: education
Priority: optional
Provides: glim-dictionary
Conflicts: glim-dictionary
Replaces: glim-dictionary
Description: English to Vietnamese screen dictionary
 Point at a word in any application and hold Alt.
END
    tar --owner=0 --group=0 -C "$workspace/control" -czf "$workspace/control.tar.gz" control
    printf '2.0\n' > "$workspace/debian-binary"
    (cd "$workspace" && ar rc "glim-dict_${deb}.deb" debian-binary control.tar.gz data.tar.xz)
    mv "$workspace/glim-dict_${deb}.deb" "$folder/"
fi
mv "$workspace/data.tar.xz" "$folder/glim-linux-$arch.tar.xz"
du -sh "$folder"/glim*
