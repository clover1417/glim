import QtQuick
import QtTest
import "../../ui"

Item {
    id: scene
    width: 400
    height: 200

    QtObject {
        id: editor
        property var values: ({
                "default/hold": "Alt",
                "default/expand": "F6"
            })
        property var saved: []
        function set(key, value) {
            saved = saved.concat([[key, value]]);
        }
    }
    Column {
        anchors.fill: parent
        KeyDelegate {
            id: hold
            width: parent.width
            text: "Hold"
            setting: "default/hold"
            chord: true
        }
        KeyDelegate {
            id: expand
            width: parent.width
            text: "Details"
            setting: "default/expand"
        }
    }
    TestCase {
        name: "KeyDelegate"
        when: windowShown

        function init() {
            editor.saved = [];
        }
        function test_modifier_alone() {
            mouseClick(hold);
            verify(hold.recording);
            keyPress(Qt.Key_Alt, Qt.AltModifier);
            verify(hold.recording);
            keyRelease(Qt.Key_Alt);
            compare(editor.saved, [["default/hold", "Alt"]]);
            verify(!hold.recording);
        }
        function test_chord_with_key() {
            mouseClick(hold);
            keyPress(Qt.Key_Control, Qt.ControlModifier);
            keyPress(Qt.Key_Shift, Qt.ControlModifier | Qt.ShiftModifier);
            keyPress(Qt.Key_K, Qt.ControlModifier | Qt.ShiftModifier);
            compare(editor.saved, [["default/hold", "Ctrl+Shift+K"]]);
        }
        function test_single_key() {
            mouseClick(expand);
            keyPress(Qt.Key_Alt, Qt.AltModifier);
            keyRelease(Qt.Key_Alt);
            verify(expand.recording);
            keyClick(Qt.Key_F7);
            compare(editor.saved, [["default/expand", "F7"]]);
        }
        function test_escape_cancels() {
            mouseClick(expand);
            keyClick(Qt.Key_Escape);
            verify(!expand.recording);
            compare(editor.saved.length, 0);
        }
        function test_moving_focus_cancels() {
            mouseClick(expand);
            mouseClick(hold);
            verify(!expand.recording);
            verify(hold.recording);
            keyClick(Qt.Key_Escape);
        }
    }
}
