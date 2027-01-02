pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Layouts
import QtQuick.Templates as T
import QtQuick.Controls.impl

GridLayout {
    id: nav
    required property int selected
    property bool vertical: false
    property bool compact: false
    signal chosen(int index)
    columns: vertical ? 1 : Desktop.pages.length
    columnSpacing: Desktop.small
    rowSpacing: Desktop.small

    Repeater {
        model: Desktop.pages
        T.ItemDelegate {
            id: button
            icon.color: palette.windowText
            required property int index
            required property string modelData
            Layout.fillWidth: true
            Layout.preferredWidth: !nav.vertical ? Desktop.unit * 7 + Desktop.gap : implicitWidth
            implicitWidth: implicitContentWidth + horizontalPadding * 2
            implicitHeight: Math.max(Desktop.unit * 2, implicitContentHeight + Desktop.small * 2)
            horizontalPadding: nav.compact ? Desktop.small : Desktop.gap + Desktop.small
            focusPolicy: Qt.StrongFocus
            text: modelData
            highlighted: index === nav.selected
            Accessible.selected: highlighted
            Accessible.role: Accessible.PageTab
            onClicked: nav.chosen(index)
            Keys.onReturnPressed: clicked()
            Keys.onLeftPressed: if (!nav.vertical) nav.step(index - 1)
            Keys.onRightPressed: if (!nav.vertical) nav.step(index + 1)
            Keys.onDownPressed: if (nav.vertical) nav.step(index + 1)
            Keys.onUpPressed: if (nav.vertical) nav.step(index - 1)
            icon.source: Qt.resolvedUrl(Desktop.icons[index] + ".svg")
            icon.width: Desktop.unit
            icon.height: Desktop.unit
            contentItem: IconLabel {
                text: button.text
                icon: button.icon
                spacing: nav.compact ? Desktop.small : Desktop.gap
                display: nav.compact ? T.AbstractButton.TextUnderIcon : T.AbstractButton.TextBesideIcon
                alignment: nav.vertical ? Qt.AlignLeft | Qt.AlignVCenter : Qt.AlignCenter
                font.weight: nav.vertical ? Font.Normal : Font.DemiBold
                color: button.palette.windowText
            }
            background: Rectangle {
                radius: Desktop.radius
                color: Qt.alpha(button.palette.windowText, button.highlighted ? (nav.vertical ? 0.06 : 0.11)
                    : button.hovered ? 0.06 : 0)
                border.color: button.visualFocus ? button.palette.highlight : "transparent"
                Behavior on color { ColorAnimation { duration: Desktop.duration } }
                Rectangle {
                    visible: nav.vertical && button.highlighted
                    anchors.verticalCenter: parent.verticalCenter
                    width: Desktop.small
                    height: Desktop.unit
                    radius: width / 2
                    color: button.palette.highlight
                }
            }
        }
        id: entries
    }
    function step(i) {
        const next = (i + entries.count) % entries.count;
        chosen(next);
        entries.itemAt(next).forceActiveFocus(Qt.TabFocusReason);
    }
}
