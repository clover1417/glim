import QtQuick
import QtQuick.Controls as Controls
import org.kde.kirigami as Kirigami

// One looked-up sentence with its card below. Click to open the details.
Controls.AbstractButton {
    id: root

    required property int index
    required property string modelData
    property bool expanded: false
    readonly property real gap: Kirigami.Units.gridUnit

    implicitHeight: contentItem.implicitHeight + topPadding + bottomPadding
    padding: gap
    Accessible.name: expanded ? "Card preview with details" : "Card preview"
    onClicked: expanded = !expanded

    background: Rectangle {
        Kirigami.Theme.colorSet: Kirigami.Theme.View
        Kirigami.Theme.inherit: false
        color: Kirigami.Theme.backgroundColor
    }
    contentItem: Item {
        implicitHeight: sentence.implicitHeight + Kirigami.Units.smallSpacing + card.height

        Behavior on implicitHeight {
            NumberAnimation {
                duration: Kirigami.Units.longDuration
                easing.type: Easing.OutCubic
            }
        }
        Text {
            id: sentence
            anchors.horizontalCenter: parent.horizontalCenter
            width: Math.min(implicitWidth, parent.width)
            horizontalAlignment: Text.AlignHCenter
            wrapMode: Text.Wrap
            text: root.modelData
            textFormat: Text.StyledText
            color: Kirigami.Theme.textColor
            font.pointSize: Kirigami.Theme.defaultFont.pointSize * 1.2
        }
        Image {
            id: card
            anchors.top: sentence.bottom
            anchors.topMargin: Kirigami.Units.smallSpacing
            anchors.horizontalCenter: parent.horizontalCenter
            source: "image://card/" + root.index + (root.expanded ? "/details/" : "/short/") + editor.revision
            cache: false
            width: Math.min(implicitWidth / 2, parent.width)
            height: implicitWidth ? implicitHeight * width / implicitWidth : 0
        }
    }
    HoverHandler {
        cursorShape: Qt.PointingHandCursor
    }
}
