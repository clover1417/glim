import QtQuick
import QtQuick.Controls as Controls
import QtQuick.Layouts

Rectangle {
    id: row
    required property string label
    property string description
    default property alias controls: field.data
    readonly property int edge: Desktop.gap + Desktop.small
    readonly property bool stacked: layout.width < field.implicitWidth + layout.columnSpacing
        + Math.min(caption.implicitWidth, Desktop.unit * 10)
    Layout.fillWidth: true
    implicitHeight: layout.implicitHeight + Desktop.rowPad * 2
    color: Desktop.windows ? caption.palette.base : "transparent"
    radius: Desktop.radius
    border.color: Desktop.windows ? Desktop.divider(caption) : "transparent"

    Rectangle {
        visible: !Desktop.windows && row.y > 0
        x: row.edge
        width: parent.width - x * 2
        height: Desktop.line
        color: Desktop.divider(caption)
    }

    GridLayout {
        id: layout
        x: row.edge
        y: Desktop.rowPad
        width: Math.max(0, parent.width - x * 2)
        columns: row.stacked ? 1 : 2
        columnSpacing: Desktop.gap
        rowSpacing: Desktop.small
        ColumnLayout {
            Layout.fillWidth: true
            spacing: Desktop.small
            Controls.Label {
                id: caption
                objectName: "caption"
                Layout.fillWidth: true
                text: row.label
                textFormat: Text.PlainText
                wrapMode: Text.Wrap
                TapHandler {
                    enabled: field.children.length === 1
                    onTapped: {
                        const control = field.children[0];
                        if (control?.enabled && typeof control.click === "function")
                            control.click();
                        else
                            control?.forceActiveFocus(Qt.MouseFocusReason);
                    }
                }
            }
            Controls.Label {
                visible: row.description.length > 0
                Layout.fillWidth: true
                opacity: 0.78
                font.pixelSize: Desktop.linux ? Math.round(caption.font.pixelSize * 0.93) : caption.font.pixelSize
                text: row.description
                wrapMode: Text.Wrap
                textFormat: Text.PlainText
            }
        }
        RowLayout {
            id: field
            Layout.fillWidth: false
            Layout.alignment: row.stacked ? Qt.AlignLeft : Qt.AlignRight
            Layout.maximumWidth: Math.min(implicitWidth, layout.width)
            spacing: Desktop.small
        }
    }
}
