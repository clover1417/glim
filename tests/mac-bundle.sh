#!/usr/bin/env bash
set -euo pipefail
work=$(mktemp -d /tmp/glim.XXXXXX)
export XDG_RUNTIME_DIR="$work" XDG_CONFIG_HOME="$work/config"
homebrew=$(brew --prefix)
kde=${QML_IMPORT_PATH:-}
unset CMAKE_PREFIX_PATH QML_IMPORT_PATH QML2_IMPORT_PATH QT_PLUGIN_PATH DYLD_LIBRARY_PATH DYLD_FRAMEWORK_PATH
ditto -x -k "$1" "$work/Applications Folder"
app="$work/Applications Folder/Glim.app"
codesign --verify --deep --strict "$app"
if find "$app" \( -name .git -o -name '*.cpp' -o -name '*.mm' -o -name CMakeCache.txt -o -name '*.dSYM' \) -print | grep .; then
    echo "Build or source files found inside Glim.app" >&2
    exit 1
fi
if find "$app" \( -iname 'libjbig*.dylib' -o -iname 'liblzo*.dylib' \) -print | grep .; then
    echo "Unexpected image or archive codec in Glim.app" >&2
    exit 1
fi
bin="$app/Contents/MacOS/glim"
# Test the real per-user registration without touching the runner's login items.
export HOME="$work/home"
mkdir -p "$HOME"
export CFFIXED_USER_HOME="$HOME"
agent="$HOME/Library/LaunchAgents/io.github.clover1417.glim.reader.plist"
test "$("$bin" startup)" = off
test "$("$bin" startup on)" = on
plutil -lint "$agent"
program=$(plutil -extract ProgramArguments.0 raw "$agent")
action=$(plutil -extract ProgramArguments.1 raw "$agent")
test "$program" -ef "$bin"
test "$action" = serve
test "$(plutil -extract RunAtLoad raw "$agent")" = true
capture=$(cd "${2:-build}" && pwd)/glim-mac-capture
cd "$work"
window=
cleanup() {
    "$bin" quit || true
    if [[ -n $window ]]; then
        kill "$window" 2>/dev/null || true
        grep -v '^dyld\[' "$work/gui.log" || true
    fi
    rm -rf "$work"
}
trap cleanup EXIT
"$bin" config init
"$bin" set general online=false
"$program" "$action" > "$work/reader.log" 2>&1 &
reader=$!
deadline=$((SECONDS + 30))
until "$bin" status --json | jq -e '.pid and .enabled' >/dev/null; do
    if ((SECONDS >= deadline)); then
        "$bin" quit || true
        exit 1
    fi
    sleep .25
done
test "$("$bin" startup off)" = off
test ! -e "$agent"
"$bin" status --json | jq -e --argjson reader "$reader" '.pid == $reader and .enabled'
DYLD_PRINT_LIBRARIES=1 "$bin" </dev/null 2>"$work/gui.log" &
window=$!
"$bin" on
# The reader can be ready before the settings window appears on a cold launch.
deadline=$((SECONDS + 30))
while true; do
    kill -0 "$window"
    "$capture" --settings "$window" "${RUNNER_TEMP:-$work}/Glim-settings.png" && break
    result=$?
    # Only a missing window (10) is transient. Keep capture and permission failures.
    if ((result != 10 || SECONDS >= deadline)); then
        exit "$result"
    fi
    sleep .5
done
"$bin" status --json | jq -e '.enabled and .ocr and .offline_model and .dictionary and (.online == false)'
if grep -F "$homebrew/" "$work/gui.log" ||
    { test -n "$kde" && grep -F "${kde%/qml}/" "$work/gui.log"; } ||
    { test -n "${CONDA_PREFIX:-}" && grep -F "$CONDA_PREFIX/" "$work/gui.log"; }; then
    echo "Glim loaded a library outside the application bundle" >&2
    exit 1
fi
