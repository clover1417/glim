import QtQuick
import QtQuick.Controls as Controls
import org.kde.kirigami as Kirigami

Controls.ToolButton {
    required property string label
    required property string image
    Accessible.name: label
    display: Controls.AbstractButton.IconOnly
    icon.source: Qt.resolvedUrl(image)
    icon.color: palette.windowText
    Controls.ToolTip.text: label
    Controls.ToolTip.visible: hovered || visualFocus
    Controls.ToolTip.delay: Kirigami.Units.toolTipDelay
}
