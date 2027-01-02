pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls as Controls
import QtQuick.Layouts
import org.kde.kirigami as Kirigami

Controls.ApplicationWindow {
    id: root

    readonly property list<string> pageNames: Desktop.pages
    property int pageIndex: 0
    property bool nativeToolbar: false
    readonly property bool reviewing: preview.browse
    readonly property bool sidebar: !reviewing && Desktop.windows &&
        width >= Desktop.sidebarWidth + Desktop.minForm + Desktop.inset * 2
    readonly property bool switcher: !reviewing && !Desktop.windows && !nativeToolbar
    readonly property bool compact: width < Desktop.unit * 41
    readonly property string pageTitle: pageNames[pageIndex]
    readonly property int pageWidth: Desktop.formWidth + Desktop.inset * 2

    title: reviewing ? (editor.example ? "Card Preview" : "Recent Lookups")
                    : Desktop.mac ? pageTitle : "Glim"
    visible: true
    color: Desktop.surface(root)
    width: Math.min(Desktop.mac ? pageWidth : pageWidth + Desktop.previewWidth + (Desktop.windows ? Desktop.sidebarWidth : Desktop.unit),
                    Screen.desktopAvailableWidth)
    height: Math.min(Desktop.unit * (Desktop.mac ? 39 : Desktop.windows ? 35 : 32), Screen.desktopAvailableHeight)
    minimumWidth: Desktop.minWindow
    minimumHeight: Desktop.unit * 18

    function openPage(index: int) {
        if (reviewing)
            preview.toggleView();
        pageIndex = index;
        if (activeFocusItem && !activeFocusItem.visible)
            pages.forceActiveFocus(Qt.ShortcutFocusReason);
    }
    Shortcut {
        enabled: !root.reviewing
        sequence: "Ctrl+Tab"
        onActivated: root.openPage((root.pageIndex + 1) % root.pageNames.length)
    }
    Shortcut {
        enabled: !root.reviewing
        sequence: "Ctrl+Shift+Tab"
        onActivated: root.openPage((root.pageIndex + root.pageNames.length - 1) % root.pageNames.length)
    }

    ColumnLayout {
        id: navigation
        anchors.top: parent.top
        anchors.bottom: parent.bottom
        width: root.sidebar ? Desktop.sidebarWidth : 0
        visible: root.sidebar
        enabled: visible
        Controls.Label {
            Layout.margins: Desktop.unit
            text: "Glim"
            font.weight: Font.DemiBold
        }
        Navigation {
            Layout.fillWidth: true
            Layout.leftMargin: Desktop.small
            Layout.rightMargin: Desktop.small
            vertical: true
            selected: root.pageIndex
            onChosen: index => root.openPage(index)
        }
        Item { Layout.fillHeight: true }
    }

    ColumnLayout {
        anchors.left: navigation.right
        anchors.right: parent.right
        anchors.top: parent.top
        anchors.bottom: parent.bottom
        spacing: 0

        RowLayout {
            id: actions
            visible: !root.reviewing
            Layout.fillWidth: true
            Layout.leftMargin: root.compact ? Desktop.small : Desktop.inset
            Layout.rightMargin: Desktop.gap
            Layout.topMargin: root.compact ? Desktop.small : Desktop.gap
            Layout.bottomMargin: Layout.topMargin
            spacing: Desktop.gap
            Image {
                visible: Desktop.linux
                source: "../assets/glim.svg"
                sourceSize: Qt.size(Desktop.unit * 2, Desktop.unit * 2)
                Layout.preferredHeight: Desktop.unit * 2
                Layout.preferredWidth: Layout.preferredHeight
            }
            Controls.Label {
                visible: Desktop.linux
                text: "glim"
                font.pixelSize: Desktop.unit
                font.weight: Font.Bold
            }
            Item { visible: Desktop.linux; Layout.fillWidth: true }
            Navigation {
                Layout.fillWidth: false
                visible: root.switcher && !root.compact
                enabled: visible
                selected: root.pageIndex
                onChosen: index => root.openPage(index)
            }
            Item { visible: Desktop.linux && !root.compact; Layout.fillWidth: true }
            Controls.ToolButton {
                id: menuButton
                visible: Desktop.windows && !root.sidebar
                enabled: visible
                text: "Pages"
                display: Controls.AbstractButton.IconOnly
                icon.source: "menu.svg"
                onClicked: sections.open()
                Controls.Menu {
                    id: sections
                    y: menuButton.height
                    Repeater {
                        model: root.pageNames
                        Controls.MenuItem {
                            required property string modelData
                            required property int index
                            text: modelData
                            checkable: true
                            autoExclusive: true
                            checked: root.pageIndex === index
                            onTriggered: root.openPage(index)
                        }
                    }
                }
            }
            Controls.Label {
                visible: Desktop.windows
                Layout.fillWidth: true
                text: root.pageTitle
                elide: Text.ElideRight
                font.pixelSize: root.compact ? Desktop.unit : Desktop.unit + Desktop.gap
                font.weight: Font.DemiBold
                Accessible.role: Accessible.Heading
            }
            Controls.Switch {
                id: enable
                objectName: "enableLookup"
                text: Desktop.windows && root.compact ? "" : "Enable lookup"
                Accessible.name: "Enable lookup"
                Controls.ToolTip.text: checked ? "Pause lookup" : "Enable lookup"
                Controls.ToolTip.visible: !text && (hovered || visualFocus)
                checked: !!editor.runtime.enabled
                enabled: !editor.switching
                onToggled: editor.toggle()
            }
            Item {
                visible: Desktop.mac
                Layout.fillWidth: true
            }
            IconAction {
                id: more
                label: "More options"
                Controls.ToolTip.visible: !menu.visible && (hovered || visualFocus)
                image: Desktop.linux ? "menu.svg" : "more.svg"
                onClicked: menu.open()
                Controls.Menu {
                    id: menu
                    x: more.width - width
                    y: more.height
                    Controls.MenuItem {
                        text: "Open configuration file"
                        onTriggered: editor.openConfig()
                    }
                    Controls.MenuItem {
                        text: "Privacy and credits"
                        onTriggered: about.open()
                    }
                }
            }
        }
        Rectangle {
            visible: !root.reviewing && !Desktop.windows
            Layout.fillWidth: true
            implicitHeight: Desktop.line
            color: Desktop.divider(root)
        }
        Controls.ScrollView {
            id: notices
            objectName: "notices"
            Layout.fillWidth: true
            Layout.preferredHeight: Math.min(messages.implicitHeight, root.height / 5)
            Layout.maximumHeight: Layout.preferredHeight
            Layout.minimumHeight: 0
            contentWidth: availableWidth
            contentHeight: messages.implicitHeight
            clip: true
            ColumnLayout {
                id: messages
                width: notices.availableWidth
                spacing: 0
                Kirigami.InlineMessage {
                    Layout.fillWidth: true
                    Layout.margins: Desktop.small
                    type: Kirigami.MessageType.Error
                    text: editor.error || editor.runtime.error || editor.runtime.warning || editor.runtime.screenshot_error || ""
                    visible: text.length > 0
                }
                Kirigami.InlineMessage {
                    Layout.fillWidth: true
                    Layout.margins: Desktop.small
                    text: editor.runtime.notice || ""
                    visible: text.length > 0
                    showCloseButton: true
                }
            }
        }
        RowLayout {
            Layout.fillWidth: true
            Layout.margins: Desktop.small
            visible: editor.updates.reminder
            Controls.Label {
                Layout.fillWidth: true
                Layout.leftMargin: Desktop.gap
                text: "Glim " + editor.updates.available + " is available"
                wrapMode: Text.Wrap
            }
            Controls.Button {
                objectName: "updateNow"
                text: "Update"
                onClicked: editor.updates.update()
            }
            Controls.ToolButton {
                text: "Dismiss"
                onClicked: editor.updates.dismiss()
            }
        }
        Item {
            id: panes
            readonly property bool beside: !root.reviewing && !Desktop.mac &&
                width >= Desktop.minForm + Desktop.previewWidth + Desktop.inset * 2
            Layout.fillWidth: true
            Layout.fillHeight: true
            Layout.alignment: Qt.AlignHCenter
            Layout.maximumWidth: root.reviewing ? root.width : root.pageWidth + (Desktop.mac ? 0 : Desktop.previewWidth + Desktop.unit * 3)
            Layout.minimumHeight: 0

            StackLayout {
                id: pages
                objectName: "pages"
                anchors.top: panes.beside ? parent.top : previewPane.bottom
                anchors.left: parent.left
                anchors.right: panes.beside ? previewPane.left : parent.right
                anchors.bottom: parent.bottom
                visible: !root.reviewing
                currentIndex: root.pageIndex
                onCurrentIndexChanged: transition.restart()
                NumberAnimation on opacity {
                    id: transition
                    running: false
                    from: 0.65
                    to: 1
                    duration: Desktop.duration
                }
                PageScroll {
                    SettingsPage {}
                }
                AppearancePage {
                    id: appearance
                    enabled: editor.editable
                }
                ApplicationsPage {
                    enabled: editor.editable
                    id: apps
                    objectName: "applications"
                }
            }
            Rectangle {
                id: previewPane
                objectName: "previewPane"
                anchors.top: parent.top
                anchors.right: parent.right
                width: panes.beside ? Math.min(Desktop.previewWidth + Desktop.unit * 3,
                                              Math.max(Desktop.previewWidth, panes.width - root.pageWidth)) : panes.width
                height: root.reviewing || panes.beside ? panes.height : Math.min(panes.height * 0.33, Desktop.unit * 12)
                color: root.color
                CardPreview {
                    id: preview
                    objectName: "cardPreview"
                    anchors.fill: parent
                    anchors.rightMargin: panes.beside ? Desktop.inset : 0
                    side: panes.beside
                    editing: appearance.visible && appearance.editing
                    editingDetails: appearance.visible && appearance.editingDetails
                    profile: apps.visible && apps.profile ? apps.profile : "default"
                }
            }
        }
        Navigation {
            visible: root.switcher && root.compact
            enabled: visible
            Layout.fillWidth: true
            Layout.margins: Desktop.small
            compact: true
            selected: root.pageIndex
            onChosen: index => root.openPage(index)
        }
    }
    AboutPage {
        id: about
        parent: Controls.Overlay.overlay
    }
}
