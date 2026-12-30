import QtQuick
import QtQuick.Controls as Controls
import QtQuick.Layouts
import org.kde.kirigami as Kirigami

ColumnLayout {
    id: root

    property bool browse: false
    property int index: 0
    readonly property bool above: editor.values["widget/position"] === "above"
    readonly property int count: editor.samples.length
    readonly property bool expanded: browse && details.checked
    spacing: Kirigami.Units.smallSpacing

    function toggleView() {
        browse = !browse;
        if (browse) {
            details.checked = true;
            back.forceActiveFocus(Qt.TabFocusReason);
        } else {
            expand.forceActiveFocus(Qt.BacktabFocusReason);
        }
        view.contentItem.contentY = 0;
    }

    Shortcut {
        enabled: root.browse && root.visible
        sequences: ["Escape", "Alt+Left"]
        onActivated: root.toggleView()
    }

    function showEntry(i) {
        index = count ? (i + count) % count : 0;
        view.contentItem.contentY = 0;
    }
    onCountChanged: if (index >= count) showEntry(0)
    onExpandedChanged: view.contentItem.contentY = 0
    Keys.onLeftPressed: if (browse) showEntry(index - 1)
    Keys.onRightPressed: if (browse) showEntry(index + 1)

    RowLayout {
        id: tools
        Layout.fillWidth: true
        Layout.margins: Kirigami.Units.largeSpacing
        Controls.Label {
            visible: !root.browse
            Layout.leftMargin: Kirigami.Units.largeSpacing
            text: "Preview"
            font.weight: Font.DemiBold
        }
        Controls.ToolButton {
            id: back
            visible: root.browse
            text: "Settings"
            icon.name: "go-previous"
            onClicked: root.toggleView()
        }
        Item { Layout.fillWidth: true }
        Controls.ToolButton {
            visible: root.count > 1
            text: "Previous lookup"
            icon.name: "go-previous"
            display: Controls.AbstractButton.IconOnly
            onClicked: root.showEntry(root.index - 1)
        }
        Controls.Label {
            visible: root.count > 1
            text: (root.index + 1) + " of " + root.count
        }
        Controls.ToolButton {
            visible: root.count > 1
            text: "Next lookup"
            icon.name: "go-next"
            display: Controls.AbstractButton.IconOnly
            onClicked: root.showEntry(root.index + 1)
        }
        Item { Layout.fillWidth: true }
        Controls.ToolButton {
            id: expand
            visible: !root.browse
            text: "Show details"
            onClicked: root.toggleView()
        }
        Controls.CheckBox {
            id: details
            visible: root.browse
            text: "Show details"
            checked: true
        }
    }

    Controls.ScrollView {
        id: view
        Layout.fillWidth: true
        Layout.fillHeight: true
        Layout.minimumHeight: 0
        Layout.leftMargin: Kirigami.Units.largeSpacing
        Layout.bottomMargin: Layout.leftMargin
        Layout.rightMargin: Layout.leftMargin
        clip: true
        contentWidth: availableWidth
        contentHeight: content.implicitHeight
        background: null
        GridLayout {
            id: content
            width: view.availableWidth
            height: Math.max(implicitHeight, view.availableHeight)
            columns: 1
            rowSpacing: editor.values["widget/margin"] * editor.values["widget/scale"]
            Controls.Label {
                id: sentence
                visible: root.browse || view.availableHeight >= implicitHeight + content.rowSpacing + card.implicitHeight
                Layout.row: root.above ? 1 : 0
                Layout.column: 0
                Layout.preferredWidth: content.width
                Layout.alignment: Qt.AlignHCenter | (root.above ? Qt.AlignTop : Qt.AlignBottom)
                horizontalAlignment: Text.AlignHCenter
                wrapMode: Text.Wrap
                text: editor.samples[root.index] ?? ""
                textFormat: Text.StyledText
            }
            Image {
                id: card
                Layout.row: root.above ? 0 : 1
                Layout.column: 0
                Layout.alignment: Qt.AlignHCenter | (root.above ? Qt.AlignBottom : Qt.AlignTop)
                sourceSize: Qt.size(Math.max(1, content.width), 0)
                source: root.visible ? "image://card/" + root.index + (root.expanded ? "/details/" : "/short/")
                                       + editor.revision : ""
                cache: false
                fillMode: Image.Pad
                smooth: false
                Layout.maximumWidth: content.width
                Accessible.role: Accessible.Graphic
                Accessible.name: editor.description(root.index, root.expanded)
                HoverHandler { cursorShape: Qt.PointingHandCursor }
                TapHandler {
                    onTapped: {
                        if (root.browse)
                            details.toggle();
                        else
                            root.toggleView();
                    }
                }
            }
        }
    }
}
