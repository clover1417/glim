import QtQuick
import QtQuick.Controls as Controls
import QtQuick.Layouts
import org.kde.kirigami as Kirigami

Controls.ScrollView {
    id: root

    default property alias sections: body.data
    property int inset: Desktop.inset
    implicitWidth: Desktop.formWidth + inset * 2
    contentWidth: availableWidth
    contentHeight: body.implicitHeight + inset * 2
    clip: true
    background: null
    padding: 0

    onAvailableWidthChanged: Qt.callLater(revealFocus)
    onAvailableHeightChanged: Qt.callLater(revealFocus)
    onContentHeightChanged: Qt.callLater(revealFocus)

    function toTop() {
        contentItem.contentY = 0;
    }
    function revealFocus() {
        const item = Window.window?.activeFocusItem;
        if (!activeFocus || !item || item === root || !visible || contentHeight <= availableHeight)
            return;
        const area = item.mapToItem(contentItem.contentItem, 0, 0, item.width, item.height);
        const margin = Kirigami.Units.largeSpacing;
        const bottom = area.y + area.height + margin;
        if (bottom > contentItem.contentY + availableHeight)
            contentItem.contentY = Math.min(contentHeight - availableHeight, bottom - availableHeight);
        if (area.y - margin < contentItem.contentY)
            contentItem.contentY = Math.max(0, area.y - margin);
    }
    Connections {
        target: root.Window.window
        function onActiveFocusItemChanged() {
            if (root.activeFocus)
                Qt.callLater(root.revealFocus);
        }
    }

    contentChildren: [
        ColumnLayout {
            id: body
            x: (root.availableWidth - width) / 2
            y: root.inset
            width: Math.max(0, Math.min(root.availableWidth - root.inset * 2, root.implicitWidth))
            spacing: Desktop.small
        }
    ]
}
