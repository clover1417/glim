import QtQuick
import QtQuick.Controls as Controls
import org.kde.kirigami as Kirigami
import org.kde.kirigamiaddons.formcard as FormCard

FormCard.FormTextDelegate {
    id: root

    required property string setting
    // A chord accepts modifiers, alone or with a key. Otherwise only one key is recorded.
    property bool chord: false
    property bool recording: false
    property string combo: ""

    function finish(keys) {
        recording = false;
        combo = "";
        editor.set(setting, keys);
    }

    onClicked: {
        recording = true;
        forceActiveFocus();
    }
    onActiveFocusChanged: if (!activeFocus)
        recording = false

    focusPolicy: Qt.StrongFocus
    background: FormCard.FormDelegateBackground {
        control: root
    }
    Accessible.role: Accessible.Button
    Accessible.onPressAction: clicked()

    trailing: Controls.Label {
        text: root.recording ? (root.combo || "Press keys") : (editor.values[root.setting] ?? "").replace(/\+/g, " + ")
        color: root.recording ? Kirigami.Theme.highlightColor : Kirigami.Theme.disabledTextColor

        Behavior on color {
            ColorAnimation {
                duration: Kirigami.Units.shortDuration
            }
        }
    }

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
            combo = "";
            return;
        }
        const held = [[Qt.ControlModifier, Qt.Key_Control, "Ctrl"], [Qt.AltModifier, Qt.Key_Alt, "Alt"], [Qt.ShiftModifier, Qt.Key_Shift, "Shift"], [Qt.MetaModifier, Qt.Key_Meta, "Meta"]].filter(m => (event.modifiers & m[0]) || event.key === m[1]).map(m => m[2]);
        let key = "";
        if ((event.key >= Qt.Key_A && event.key <= Qt.Key_Z) || (event.key >= Qt.Key_0 && event.key <= Qt.Key_9))
            key = String.fromCharCode(event.key);
        else if (event.key >= Qt.Key_F1 && event.key <= Qt.Key_F12)
            key = "F" + (event.key - Qt.Key_F1 + 1);
        else if (event.key === Qt.Key_Space)
            key = "Space";
        if (!chord) {
            if (key)
                finish(key);
            return;
        }
        combo = held.concat(key || []).join("+");
        if (key)
            finish(combo);
    }
    Keys.onReleased: event => {
        if (recording && chord && combo && !event.isAutoRepeat) {
            event.accepted = true;
            finish(combo);
        }
    }
}
