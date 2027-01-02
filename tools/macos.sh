#!/usr/bin/env bash
# Run on the target Mac: tools/macos.sh BUILD OUTPUT KIRIGAMI_PREFIX [KIRIGAMI_SOURCE]
set -euo pipefail
root=$(cd "$(dirname "$0")/.." && pwd)
build=$(cd "$1" && pwd)
out=$2
kde=$(cd "$3" && pwd)
version=$(sed -n 's/^CMAKE_PROJECT_VERSION:STATIC=//p' "$build/CMakeCache.txt")
minimum=$(sed -n 's/^CMAKE_OSX_DEPLOYMENT_TARGET:[^=]*=//p' "$build/CMakeCache.txt")
test -n "$version" && test -n "$minimum" || exit 1
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
app="$work/Glim.app"
contents="$app/Contents"
resources="$contents/Resources"
mkdir -p "$contents/MacOS" "$resources" "$out" "$work/Glim.iconset"
cmake --install "$build" --prefix "$work/stage" > /dev/null
# macdeployqt needs the build tree's library search paths.
cp "$build/glim" "$contents/MacOS/glim"
mv "$work/stage/share/glim" "$resources/glim"
ln -s Resources "$contents/share"
python3 "$root/tools/check_index.py" "$resources/glim" --installed

licenses="$resources/Licenses"
mkdir -p "$licenses"
cp -R "${4:-$kde/../kirigami}/LICENSES" "$licenses/Kirigami"
if [[ -n ${CONDA_PREFIX:-} && -d $CONDA_PREFIX/conda-meta ]]; then
    python3 "$root/tools/sources.py" conda "$CONDA_PREFIX" "$resources/glim/THIRD-PARTY.json" \
        --kirigami "${4:-$kde/../kirigami}"
    jq -r '[.name,.version,.license,.subdir,.fn,.sha256] | @tsv' "$CONDA_PREFIX"/conda-meta/*.json > "$licenses/Conda.tsv"
    jq -r '.link.source' "$CONDA_PREFIX"/conda-meta/*.json | while IFS= read -r package; do
        test -d "$package/info/licenses" || continue
        cp -R "$package/info/licenses" "$licenses/$(basename "$package")"
    done
else
    brew_root=$(brew --prefix)
    runtimes=(qtdeclarative qtshadertools tesseract)
    {
        printf '%s\n' "${runtimes[@]}"
        brew deps --union "${runtimes[@]}"
    } | sort -u | while IFS= read -r name; do
        prefix="$brew_root/opt/$name"
        test -d "$prefix" || continue
        printf '%s %s https://formulae.brew.sh/formula/%s\n' "$name" "$(basename "$(readlink "$prefix")")" "$name"
        for notice in "$prefix"/{LICEN[SC]E,COPYING,NOTICE,COPYRIGHT}*; do
            test -e "$notice" || continue
            mkdir -p "$licenses/$name"
            cp -RL "$notice" "$licenses/$name/"
        done
    done > "$licenses/Homebrew.txt"
    python3 "$root/tools/sources.py" brew "$licenses/Homebrew.txt" "$resources/glim/THIRD-PARTY.json" \
        --kirigami "${4:-$kde/../kirigami}"
fi

for size in 16 32 128 256 512; do
    icon="$work/Glim.iconset/icon_${size}x${size}"
    rsvg-convert -w "$size" "$root/assets/glim.svg" > "$icon.png"
    rsvg-convert -w "$((2 * size))" "$root/assets/glim.svg" > "$icon@2x.png"
done
iconutil -c icns "$work/Glim.iconset" -o "$resources/Glim.icns"
cat > "$contents/Info.plist" <<PLIST
<?xml version="1.0" encoding="UTF-8"?>
<!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" "http://www.apple.com/DTDs/PropertyList-1.0.dtd">
<plist version="1.0">
<dict>
    <key>CFBundleName</key><string>Glim</string>
    <key>CFBundleDisplayName</key><string>Glim</string>
    <key>CFBundleExecutable</key><string>glim</string>
    <key>CFBundleIdentifier</key><string>io.github.clover1417.glim</string>
    <key>CFBundleIconFile</key><string>Glim.icns</string>
    <key>CFBundlePackageType</key><string>APPL</string>
    <key>CFBundleShortVersionString</key><string>$version</string>
    <key>CFBundleVersion</key><string>$version</string>
    <key>LSMinimumSystemVersion</key><string>$minimum</string>
    <key>NSHighResolutionCapable</key><true/>
    <key>NSScreenCaptureUsageDescription</key><string>Glim reads the words under your pointer and in regions you select.</string>
</dict>
</plist>
PLIST
agents="$contents/Library/LaunchAgents"
mkdir -p "$agents"
label=io.github.clover1417.glim.reader
cat > "$agents/$label.plist" <<PLIST
<?xml version="1.0" encoding="UTF-8"?>
<!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" "http://www.apple.com/DTDs/PropertyList-1.0.dtd">
<plist version="1.0">
<dict>
    <key>Label</key><string>$label</string>
    <key>BundleProgram</key><string>Contents/MacOS/glim</string>
    <key>ProgramArguments</key><array><string>glim</string><string>login</string></array>
    <key>RunAtLoad</key><true/>
    <key>AbandonProcessGroup</key><true/>
</dict>
</plist>
PLIST
plutil -lint "$contents/Info.plist" "$agents/$label.plist"

# Qt otherwise omits SVG image decoding for applications without a direct QtSvg link.
plugins=$(qtpaths --query QT_INSTALL_PLUGINS)
mkdir -p "$contents/PlugIns/imageformats"
cp "$plugins/imageformats/libqsvg.dylib" "$contents/PlugIns/imageformats/"
while IFS= read -r platform; do
    mkdir -p "$contents/PlugIns/kf6/kirigami"
    cp -RL "$platform" "$contents/PlugIns/kf6/kirigami/"
done < <(find "$kde" -type d -path '*/kf6/kirigami/platform')
deploy=("$app" -appstore-compliant -qmldir="$root/ui" -qmlimport="$kde/qml" -libpath="$kde/lib")
if [[ -n ${GLIM_SIGN_IDENTITY:-} ]]; then
    deploy+=("-sign-for-notarization=$GLIM_SIGN_IDENTITY")
fi
macdeployqt "${deploy[@]}"
test -f "$resources/qml/org/kde/kirigami/qmldir"
test -f "$contents/PlugIns/platforms/libqcocoa.dylib"
test -f "$contents/PlugIns/sqldrivers/libqsqlite.dylib"
codesign --verify --deep --strict --verbose "$app"
archive="$out/Glim-macOS-$(uname -m).zip"
ditto -c -k --keepParent "$app" "$work/Glim.zip"
mv "$work/Glim.zip" "$archive"
du -h "$archive"
