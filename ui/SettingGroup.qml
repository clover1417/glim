import QtQuick
import QtQuick.Controls as Controls
import QtQuick.Layouts

ColumnLayout {
    id: group
    required property string title
    default property alias fields: rows.data
    Layout.fillWidth: true
    spacing: Desktop.small

    Controls.Label {
        id: heading
        Layout.fillWidth: true
        Layout.bottomMargin: Desktop.small
        text: group.title
        font.weight: Font.DemiBold
        Accessible.role: Accessible.Heading
    }
    Rectangle {
        Layout.fillWidth: true
        implicitHeight: rows.implicitHeight + rows.y * 2
        color: Desktop.windows ? "transparent" : heading.palette.base
        radius: Desktop.radius
        border.color: Desktop.windows ? "transparent" : Desktop.divider(heading)
        ColumnLayout {
            id: rows
            y: Desktop.mac ? Desktop.small : 0
            width: parent.width
            spacing: Desktop.windows ? Desktop.small : 0
        }
    }
}
