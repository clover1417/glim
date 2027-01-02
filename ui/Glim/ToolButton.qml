import QtQuick
import QtQuick.Templates as T
import QtQuick.Controls.impl
import ".."

T.ToolButton {
    id: button
    icon.color: palette.windowText
    implicitWidth: Math.max(implicitHeight, implicitContentWidth + horizontalPadding * 2)
    implicitHeight: Math.max(Desktop.unit * 2, implicitContentHeight + verticalPadding * 2)
    horizontalPadding: Desktop.gap
    verticalPadding: Desktop.small
    spacing: Desktop.gap
    icon.width: Desktop.unit
    icon.height: Desktop.unit
    opacity: enabled ? 1 : 0.5
    contentItem: IconLabel {
        text: button.text
        spacing: button.spacing
        icon: button.icon
        font: button.font
        display: button.display
        color: button.palette.windowText
    }
    background: Surface { control: button; flat: true }
}
