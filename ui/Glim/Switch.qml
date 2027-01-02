import QtQuick
import QtQuick.Templates as T
import ".."

T.Switch {
    id: toggle
    implicitWidth: implicitIndicatorWidth + (text ? spacing + implicitContentWidth : 0)
    implicitHeight: Math.max(implicitContentHeight, implicitIndicatorHeight + Desktop.small)
    spacing: Desktop.gap
    opacity: enabled ? 1 : 0.55
    indicator: Rectangle {
        implicitWidth: Desktop.unit * 2 + Desktop.small
        implicitHeight: Desktop.unit + Desktop.small
        anchors.right: parent.right
        anchors.verticalCenter: parent.verticalCenter
        radius: height / 2
        color: toggle.checked ? toggle.palette.highlight : Qt.alpha(toggle.palette.windowText, 0.28)
        border.color: toggle.visualFocus ? toggle.palette.windowText : "transparent"
        Behavior on color { ColorAnimation { duration: Desktop.duration } }
        Rectangle {
            width: parent.height - Desktop.small
            height: width
            radius: height / 2
            x: Desktop.small / 2 + toggle.visualPosition * (parent.width - parent.height)
            anchors.verticalCenter: parent.verticalCenter
            color: toggle.palette.highlightedText
            Behavior on x { enabled: !toggle.pressed; NumberAnimation { duration: Desktop.duration } }
        }
    }
    contentItem: Text {
        text: toggle.text
        color: toggle.palette.windowText
        verticalAlignment: Text.AlignVCenter
        font: toggle.font
    }
}
