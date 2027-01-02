import QtQuick
import ".."

Rectangle {
    required property var control
    property bool flat: false
    radius: Desktop.gap
    color: Qt.alpha(control.palette.windowText, control.down === true ? 0.18
        : control.checked || control.hovered ? 0.12 : flat ? 0 : 0.07)
    border.color: control.visualFocus ? control.palette.highlight : "transparent"
    border.width: Desktop.line * 2
    Behavior on color { ColorAnimation { duration: Desktop.duration } }
}
