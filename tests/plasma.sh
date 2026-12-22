#!/bin/bash
# Optional integration test on KDE. The bus, compositor, screen and clipboard
# are private to this test. No key events are injected into the user's session.
set -euo pipefail
umask 077
project=$(cd "$(dirname "$0")/.." && pwd)
build=$(realpath "${1:-$project/build}")
binary=$(realpath "${2:-$build/glim}")
temp=$(mktemp -d /tmp/glim-shortcuts.XXXXXXXX)
trap 'rm -rf -- "$temp"' EXIT
mkdir -p "$temp"/{bin,run,.config,share/glim,.local/share/applications}
cp "$binary" "$temp/bin/glim"
cp "$project"/assets/{focus,pointer}.js "$temp/share/glim/"
for asset in eng.traineddata english-vi.sqlite averaged_perceptron_tagger_eng; do
    ln -s "$build/$asset" "$temp/share/glim/$asset"
done
sed "s|@CMAKE_INSTALL_FULL_BINDIR@|$temp/bin|g" "$project/assets/glim.desktop.in" > "$temp/.local/share/applications/glim.desktop"
cat > "$temp/.config/kglobalshortcutsrc" <<'CONF'
[glim]
_k_friendly_name=glim
glim_copy_screen=Alt+F8,none,Copy screen with lookup card
CONF
cat > "$temp/session.conf" <<'BUS'
<busconfig>
  <type>session</type><listen>unix:tmpdir=/tmp</listen><auth>EXTERNAL</auth>
  <policy context="default"><allow send_destination="*" send_requested_reply="false"/><allow receive_sender="*" receive_requested_reply="false"/><allow own="*"/></policy>
</busconfig>
BUS
cat > "$temp/probe" <<'PROBE'
#!/bin/bash
set -eu
test "$WAYLAND_DISPLAY" = "glim-test"
QT_QPA_PLATFORM=xcb kdialog --msgbox "Screenshot shortcut test" &
window=$!
for attempt in 1 2; do
    glim serve &
    reader=$!
    for tick in {1..50}; do
        status=$(glim status --json || true)
        if [[ $status == *'"app":"kdialog"'* ]]; then break; fi
        sleep .1
    done
    [[ $status == *'"app":"kdialog"'* ]] || { echo "$status"; exit 1; }
    component=(org.kde.kglobalaccel /component/glim org.kde.kglobalaccel.Component)
    [[ $(busctl --user call "${component[@]}" isActive) == 'b true' ]] || { echo "$status"; exit 1; }
    busctl --user call "${component[@]}" invokeShortcut s glim_copy_screen
    for tick in {1..30}; do
        status=$(glim status --json)
        if [[ $status == *'"screenshots":1,'* ]]; then break; fi
        sleep .1
    done
    [[ $status == *'"screenshots":1,'* ]] || { echo "$status"; exit 1; }
    echo "PASS: saved screenshot action, start $attempt"
    if [[ $attempt == 1 ]]; then
        kill -KILL "$reader"
        wait "$reader" 2>/dev/null || :
    else
        glim quit
        wait "$reader"
    fi
done
kill "$window"
touch "$HOME/passed"
PROBE
chmod +x "$temp/probe"
env -i HOME="$temp" XDG_RUNTIME_DIR="$temp/run" PATH="$temp/bin:/usr/bin" USER="$(id -un)" LANG=C.UTF-8 \
    XDG_SESSION_TYPE=wayland XDG_CURRENT_DESKTOP=KDE KWIN_COMPOSE=O2 KWIN_FORCE_SW_CURSOR=1 \
    LIBGL_ALWAYS_SOFTWARE=1 XWAYLAND_NO_GLAMOR=1 LP_NUM_THREADS=2 NO_AT_BRIDGE=1 \
    timeout 25s dbus-run-session --config-file="$temp/session.conf" -- \
    kwin_wayland --no-lockscreen --no-kactivities --virtual --xwayland --socket glim-test \
    --exit-with-session "$temp/probe"
test -e "$temp/passed"
