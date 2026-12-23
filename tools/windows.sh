#!/bin/sh
# Collects Glim and everything it loads in one folder that runs on any Windows: windows.sh BUILD FOLDER
# Run it in the UCRT64 shell of MSYS2 after the build.
set -e
source=$(cd "$(dirname "$0")/.." && pwd)
cmake --install "$1" --prefix "$2" > /dev/null
cd "$2/bin"
windeployqt6 --qmldir "$source/ui" --qmldir "$source/tools/style" --plugindir plugins --qml-deploy-dir qml \
    --no-translations --no-compiler-runtime glim.exe > /dev/null
mkdir -p plugins/kf6/kirigami
cp -r /ucrt64/share/qt6/plugins/kf6/kirigami/platform plugins/kf6/kirigami
printf '[Paths]\nPrefix=.\nPlugins=plugins\nQmlImports=qml\n' > qt.conf
# Qt only knows its own libraries. A library that is added can need more of them.
while :; do
    missing=$(find . -name '*.dll' -o -name '*.exe' | xargs ldd 2> /dev/null |
        awk '$3 ~ /^\/ucrt64\/bin\// { print $3 }' | sort -u |
        while read -r library; do [ -e "$(basename "$library")" ] || echo "$library"; done)
    [ -n "$missing" ] || break
    cp $missing .
done
ls . plugins qml
du -sh . | cut -f1
