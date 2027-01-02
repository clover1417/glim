import QtQuick
import QtQuick.Templates as T
import QtQuick.Controls.impl
import ".."

T.Button {
    id: button
    icon.color: palette.windowText
    implicitWidth: Math.max(Desktop.unit * 2, implicitContentWidth + leftPadding + rightPadding)
    implicitHeight: Math.max(Desktop.unit + Desktop.gap + Desktop.small, implicitContentHeight + verticalPadding * 2)
    horizontalPadding: Desktop.gap + Desktop.small
    verticalPadding: Desktop.small
    spacing: Desktop.gap
    opacity: enabled ? 1 : 0.5
    contentItem: IconLabel {
        text: button.text
        spacing: button.spacing
        icon: button.icon
        font: button.font
        display: button.display
        color: button.palette.windowText
    }
    background: Surface { control: button; flat: button.flat }
}
