pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls as Controls
import QtQuick.Layouts
import org.kde.kirigami as Kirigami

// Recent lookups side by side. Swipe, scroll sideways or use the dots to move between them.
ColumnLayout {
    id: root

    spacing: 0

    ListView {
        id: list
        Layout.fillWidth: true
        // A list without height creates no items, so it needs a first guess.
        implicitHeight: currentItem?.implicitHeight ?? Kirigami.Units.gridUnit * 9
        orientation: ListView.Horizontal
        snapMode: ListView.SnapOneItem
        highlightRangeMode: ListView.StrictlyEnforceRange
        highlightMoveDuration: Kirigami.Units.longDuration
        boundsBehavior: Flickable.StopAtBounds
        interactive: count > 1
        clip: true
        model: editor.samples
        delegate: CardPreview {
            width: ListView.view.width
            height: ListView.view.height
        }

        // Samples arrive after the list is created, which leaves it without a current item.
        onCountChanged: if (currentIndex < 0 && count > 0)
            currentIndex = 0

        Behavior on implicitHeight {
            NumberAnimation {
                duration: Kirigami.Units.longDuration
                easing.type: Easing.OutCubic
            }
        }
        Keys.onLeftPressed: decrementCurrentIndex()
        Keys.onRightPressed: incrementCurrentIndex()
    }
    Controls.PageIndicator {
        Layout.alignment: Qt.AlignHCenter
        visible: count > 1
        interactive: true
        count: list.count
        currentIndex: list.currentIndex
        onCurrentIndexChanged: list.currentIndex = currentIndex
        delegate: Rectangle {
            required property int index
            readonly property bool current: index === list.currentIndex

            implicitWidth: current ? Kirigami.Units.gridUnit : Kirigami.Units.largeSpacing
            implicitHeight: Kirigami.Units.largeSpacing
            radius: height / 2
            color: current ? Kirigami.Theme.highlightColor : Kirigami.Theme.disabledTextColor

            Behavior on implicitWidth {
                NumberAnimation {
                    duration: Kirigami.Units.shortDuration
                }
            }
        }
    }
}
