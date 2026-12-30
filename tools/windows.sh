#!/bin/sh
# Collect Glim and its runtime for the target architecture: windows.sh BUILD FOLDER
# Run it in the MSYS2 shell used for the build.
set -e -o pipefail
: "${MINGW_PREFIX:?Run in the same MSYS2 toolchain shell used to build Glim}"
source=$(cd "$(dirname "$0")/.." && pwd)
cmake -P "$source/tools/leptonica.cmake" "$1"
cmake --install "$1" --prefix "$2" > /dev/null
lept=$(cd "$1/glim-lept" && pwd)
cp -r "$lept/share/licenses" "$2/share/"
cd "$2/bin"
set -- --qmldir "$source/ui" --qmldir "$source/tools/style" --plugindir plugins --qml-deploy-dir qml \
    --skip-plugin-types qmltooling,sqldrivers --no-translations --no-compiler-runtime
# Qt 6.12 started deploying the toolchain's Leptonica and its file codecs too.
case "$(windeployqt6 --help)" in
    *--no-third-party-libraries*) set -- "$@" --no-third-party-libraries ;;
esac
windeployqt6 "$@" glim.exe > /dev/null
cp "$lept"/bin/*.dll .
mkdir -p plugins/sqldrivers plugins/kf6/kirigami
plugins="$MINGW_PREFIX/share/qt6/plugins"
cp "$plugins/sqldrivers/qsqlite.dll" plugins/sqldrivers
platform="$plugins/kf6/kirigami/platform"
if [ -d "$platform" ]; then
    cp -r "$platform" plugins/kf6/kirigami
fi
printf '[Paths]\nPrefix=.\nPlugins=plugins\nQmlImports=qml\n' > qt.conf
# Read PE imports without executing ARM64 DLLs in MSYS2's x64 ldd helper.
pending=$(find . -type f \( -iname '*.dll' -o -iname '*.exe' \))
while [ -n "$pending" ]; do
    pending=$(printf '%s\n' "$pending" | LC_ALL=C xargs -d '\n' objdump -p |
        awk '$1 == "DLL" && $2 == "Name:" { sub(/\r$/, "", $3); print $3 }' | sort -fu |
        while IFS= read -r library; do
            if [ ! -f "$library" ] && [ -f "$MINGW_PREFIX/bin/$library" ]; then
                cp "$MINGW_PREFIX/bin/$library" . || exit 1
                printf '%s\n' "$library"
            fi
        done)
done
cmake -E compare_files "$lept"/bin/libleptonica-*.dll libleptonica-6.dll
if find . \( -iname 'libjbig*.dll' -o -iname 'libtiff*.dll' \) -print | grep .; then
    echo "Unexpected document decoder in the Windows OCR runtime" >&2
    exit 1
fi
share=$(cd ../share && pwd)
python "$source/tools/check_index.py" "$share/glim" --installed
mkdir -p "$share/licenses"
packages=$({
    find . -maxdepth 1 -iname '*.dll' ! -iname 'libleptonica-*.dll' -printf "$MINGW_PREFIX/bin/%f\n"
    find plugins qml -iname '*.dll' -printf "$MINGW_PREFIX/share/qt6/%p\n"
} | xargs -d '\n' pacman -Qqo | sort -u)
pacman -Q $packages > "$lept/packages"
python "$source/tools/sources.py" msys2 "$lept/packages" "$share/glim/THIRD-PARTY.json" \
    --database /var/lib/pacman/local --leptonica "$lept/source.json"
LC_ALL=C pacman -Qi $packages | awk '
    /^Name +:/ { print "https://packages.msys2.org/packages/" $3 }
    /^(Version|URL|Licenses) +:/ { print }
    /^Licenses +:/ { print "" }
' > "$share/licenses/MSYS2.txt"
(
    cd "$MINGW_PREFIX/share"
    pacman -Qlq $packages | sed -n "s|^$MINGW_PREFIX/share/||p" |
        grep -Ei '^(licenses/.+[^/]|.+/(license|copying)(\.[^/]+)?)$' |
        xargs -d '\n' cp --parents -t "$share"
)
ls . plugins qml
du -sh . | cut -f1
