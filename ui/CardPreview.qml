import QtQuick
import QtQuick.Controls as Controls
import QtQuick.Layouts
import org.kde.kirigami as Kirigami

ColumnLayout {
    id: root

    property bool side: false
    property bool editing: false
    property bool editingDetails: false
    readonly property bool compact: !side && !browse && !editing
    readonly property bool tight: width < Desktop.unit * 25
    property string profile: "default"
    readonly property string instruction: !editor.runtime.enabled ? "Lookup is paused."
        : editor.values[profile + "/enabled"] === false
        ? (profile === "default" ? "Lookup requires an application profile." : "Lookup is off for this application.")
        : "Point at a word and hold " + Desktop.keys(editor.values[profile + "/hold"] ?? "") + "."
    property bool browse: false
    property int index: 0
    readonly property bool above: editor.values["widget/position"] === "above"
    readonly property int count: editor.samples.length
    readonly property bool expanded: browse ? details.checked : editingDetails
    spacing: Kirigami.Units.smallSpacing

    function toggleView() {
        if (!browse)
            details.checked = !editing || editingDetails;
        browse = !browse;
        if (browse) {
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
    onEditingChanged: view.contentItem.contentY = 0
    Keys.onLeftPressed: if (browse) showEntry(index - 1)
    Keys.onRightPressed: if (browse) showEntry(index + 1)

    RowLayout {
        id: tools
        Layout.fillWidth: true
        Layout.leftMargin: root.side ? 0 : Desktop.gap
        Layout.rightMargin: Layout.leftMargin
        Layout.topMargin: root.side ? Desktop.gap : 0
        spacing: Desktop.small
        Controls.Label {
            visible: !root.browse && (!root.tight || root.count <= 1)
            Layout.fillWidth: true
            elide: Text.ElideRight
            text: editor.example ? (root.side || root.tight ? "Preview" : root.instruction) : "Recent lookups"
            font.weight: Font.DemiBold
        }
        Controls.ToolButton {
            id: back
            visible: root.browse
            text: "Settings"
            display: root.tight && root.count > 1 ? Controls.AbstractButton.IconOnly : Controls.AbstractButton.TextBesideIcon
            icon.source: "back.svg"
            onClicked: root.toggleView()
        }
        Item { visible: root.browse; Layout.fillWidth: true }
        IconAction {
            visible: root.count > 1
            label: "Previous lookup"
            image: "back.svg"
            onClicked: root.showEntry(root.index - 1)
        }
        Controls.Label {
            visible: root.count > 1
            text: (root.index + 1) + " of " + root.count
        }
        IconAction {
            visible: root.count > 1
            label: "Next lookup"
            image: "next.svg"
            onClicked: root.showEntry(root.index + 1)
        }
        Item { visible: root.browse || (root.tight && root.count > 1); Layout.fillWidth: true }
        Controls.ToolButton {
            id: expand
            visible: !root.browse
            text: root.editing ? "Enlarge" : "Show details"
            icon.source: "next.svg"
            onClicked: root.toggleView()
        }
        Controls.CheckBox {
            id: details
            visible: root.browse
            text: root.tight ? "Details" : "Show details"
            checked: true
        }
    }

    Controls.ScrollView {
        id: view
        Layout.fillWidth: true
        Layout.fillHeight: true
        Layout.minimumHeight: 0
        Layout.maximumHeight: root.side ? Math.max(content.implicitHeight, Desktop.unit * 15) : root.height
        Layout.leftMargin: root.side ? 0 : Desktop.gap
        Layout.bottomMargin: Desktop.small
        Layout.rightMargin: Layout.leftMargin
        clip: true
        contentWidth: availableWidth
        contentHeight: content.implicitHeight
        background: null
        GridLayout {
            id: content
            width: view.availableWidth
            height: Math.max(implicitHeight, root.side ? Math.min(Desktop.unit * 17, view.availableHeight) : view.availableHeight)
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
                font.pixelSize: root.side || root.browse ? Desktop.unit : Desktop.unit - Desktop.small
                text: editor.samples[root.index] ?? ""
                textFormat: Text.StyledText
            }
            Image {
                id: card
                Layout.row: root.above ? 0 : 1
                Layout.column: 0
                Layout.alignment: Qt.AlignHCenter | (root.above ? Qt.AlignBottom : Qt.AlignTop)
                sourceSize: Qt.size(Math.max(1, content.width), 0)
                source: root.visible && root.count ? "image://card/" + root.index + (root.expanded ? "/details/" : "/short/")
                                       + editor.revision : ""
                cache: false
                fillMode: root.compact ? Image.PreserveAspectFit : Image.Pad
                smooth: root.compact
                Layout.maximumHeight: root.compact ? Math.max(Desktop.unit * 4, view.availableHeight) : implicitHeight
                Layout.maximumWidth: content.width
                Accessible.role: Accessible.Graphic
                Accessible.name: source.toString().length ? editor.description(root.index, root.expanded) : ""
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
    Controls.Label {
        visible: root.side && !root.browse && editor.example
        Layout.fillWidth: true
        Layout.bottomMargin: Desktop.gap
        wrapMode: Text.Wrap
        horizontalAlignment: Text.AlignHCenter
        text: root.editingDetails ? "Show details with " + Desktop.keys((editor.values["default/hold"] ?? "")
            + "+" + (editor.values["default/expand"] ?? "")) + "." : root.instruction
        opacity: 0.8
    }
    Item { visible: root.side; Layout.fillHeight: true }
}
