pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls as Controls
import QtQuick.Layouts
import org.kde.kirigami as Kirigami

Controls.Button {
    id: root

    required property string label
    required property string setting
    property bool chord: false
    property bool recording: false
    property string heldKey
    property string combo
    property string warning
    readonly property string bindingText: editor.values[setting] ?? ""
    readonly property var modifiers: [[Qt.ControlModifier, Qt.Key_Control, "Ctrl"],
                                      [Qt.AltModifier, Qt.Key_Alt, "Alt"],
                                      [Qt.ShiftModifier, Qt.Key_Shift, "Shift"],
                                      [Qt.MetaModifier, Qt.Key_Meta, "Meta"]]

    function finish(keys) {
        recording = false;
        editor.set(setting, keys);
    }

    function reject() {
        combo = "";
        warning = chord ? displayKeys("Use Alt, two modifiers, or a modifier with a letter, digit, Space or F1 to F12.")
                        : "Press a letter, digit, Space or F1 to F12 without modifiers.";
    }

    Kirigami.FormData.label: label + ":"
    Layout.minimumWidth: Kirigami.Units.gridUnit * 8
    function displayKeys(keys) {
        if (Qt.platform.os !== "osx")
            return keys;
        return keys.replace(/\bAlt\b/g, "Option").replace(/\bMeta\b/g, "Command").replace(/\bCtrl\b/g, "Control");
    }
    text: displayKeys(recording ? combo || "Press keys…" : (heldKey ? heldKey + "+" : "") + bindingText)
    Accessible.name: label + ": " + text
    readonly property string hint: !recording ? "" :
        (warning || (chord ? "Press a shortcut." : "Press a single key without modifiers.")) + " Esc cancels."
    Accessible.description: hint || "Press to change the shortcut"
    onClicked: {
        recording = !recording;
        forceActiveFocus();
    }
    onRecordingChanged: {
        combo = "";
        warning = "";
    }
    onActiveFocusChanged: if (!activeFocus) recording = false
    onVisibleChanged: if (!visible) recording = false

    Keys.priority: Keys.BeforeItem
    Keys.onShortcutOverride: event => event.accepted = recording
    Keys.onPressed: event => {
        if (!recording)
            return;
        event.accepted = true;
        if (event.isAutoRepeat)
            return;
        if (event.key === Qt.Key_Escape) {
            recording = false;
            return;
        }
        const held = modifiers.filter(m => (event.modifiers & m[0]) || event.key === m[1]).map(m => m[2]);
        if (modifiers.some(m => event.key === m[1])) {
            if (chord && (!warning || held.length === 1)) {
                warning = "";
                combo = held.join("+");
            }
            return;
        }
        let key = "";
        if ((event.key >= Qt.Key_A && event.key <= Qt.Key_Z) || (event.key >= Qt.Key_0 && event.key <= Qt.Key_9))
            key = String.fromCharCode(event.key);
        else if (event.key >= Qt.Key_F1 && event.key <= Qt.Key_F12)
            key = "F" + (event.key - Qt.Key_F1 + 1);
        else if (event.key === Qt.Key_Space)
            key = "Space";
        if (!key || chord !== (held.length > 0) || (event.modifiers & Qt.KeypadModifier)) {
            reject();
            return;
        }
        finish(held.concat(key).join("+"));
    }
    Keys.onReleased: event => {
        if (!recording || event.isAutoRepeat)
            return;
        event.accepted = true;
        if (chord && combo && modifiers.some(m => event.key === m[1])) {
            if (combo === "Alt" || combo.includes("+"))
                finish(combo);
            else
                reject();
        }
    }
}
