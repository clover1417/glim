import QtQuick
import QtQuick.Controls as Controls
import QtQuick.Layouts
import org.kde.kirigami as Kirigami

Controls.ApplicationWindow {
    id: root

    readonly property bool reviewing: preview.browse
    title: reviewing ? (editor.example ? "Card Preview" : "Recent Lookups") : "Settings"
    visible: true
    width: Math.min(Kirigami.Units.gridUnit * 32, Screen.desktopAvailableWidth)
    height: Math.min(Kirigami.Units.gridUnit * 42, Screen.desktopAvailableHeight)
    minimumWidth: Kirigami.Units.gridUnit * 20
    minimumHeight: Kirigami.Units.gridUnit * 18

    header: Controls.TabBar {
        id: tabs
        visible: !root.reviewing
        Repeater {
            id: pages
            model: ["Lookup", "Appearance", "Applications"]
            Controls.TabButton {
                required property string modelData
                width: root.width / pages.model.length
                text: modelData
                Binding on palette.brightText {
                    when: Qt.platform.os === "osx" || Qt.platform.os === "windows"
                    value: root.palette.windowText
                }
            }
        }
    }
    Shortcut {
        enabled: !root.reviewing
        sequence: "Ctrl+Tab"
        onActivated: tabs.currentIndex = (tabs.currentIndex + 1) % tabs.count
    }
    Shortcut {
        enabled: !root.reviewing
        sequence: "Ctrl+Shift+Tab"
        onActivated: tabs.currentIndex = (tabs.currentIndex + tabs.count - 1) % tabs.count
    }

    ColumnLayout {
        anchors.fill: parent
        spacing: 0
        Kirigami.InlineMessage {
            Layout.fillWidth: true
            Layout.margins: Kirigami.Units.largeSpacing
            type: Kirigami.MessageType.Error
            text: editor.error || editor.runtime.error || editor.runtime.warning || editor.runtime.screenshot_error || ""
            visible: text.length > 0
        }
        Kirigami.InlineMessage {
            Layout.fillWidth: true
            Layout.margins: Kirigami.Units.largeSpacing
            text: editor.runtime.notice || ""
            visible: text.length > 0
            showCloseButton: true
        }
        Item {
            id: panes

            readonly property bool beside: !root.reviewing && width >= Kirigami.Units.gridUnit * 42 && width > height
            Layout.fillWidth: true
            Layout.fillHeight: true

            Rectangle {
                id: previewPane
                anchors.top: parent.top
                anchors.right: parent.right
                width: panes.beside ? Math.floor(panes.width / 2) : panes.width
                height: root.reviewing || panes.beside ? panes.height : Math.min(panes.height / 2, Kirigami.Units.gridUnit * 14)
                Kirigami.Theme.inherit: false
                Kirigami.Theme.colorSet: Kirigami.Theme.View
                color: Kirigami.Theme.backgroundColor

                CardPreview {
                    id: preview
                    anchors.fill: parent
                }
            }
            StackLayout {
                enabled: editor.editable
                anchors.left: parent.left
                anchors.bottom: parent.bottom
                anchors.top: panes.beside ? parent.top : previewPane.bottom
                anchors.right: panes.beside ? previewPane.left : parent.right
                visible: !root.reviewing
                currentIndex: tabs.currentIndex
                PageScroll {
                    inset: Kirigami.Units.smallSpacing
                    SettingsPage {}
                }
                AppearancePage {}
                ApplicationsPage {}
            }
        }
    }

    footer: Controls.ToolBar {
        visible: !root.reviewing
        contentItem: RowLayout {
            spacing: Kirigami.Units.smallSpacing
            Controls.Switch {
                Layout.leftMargin: Kirigami.Units.largeSpacing
                text: "Enable lookup"
                checked: !!editor.runtime.enabled
                enabled: !editor.switching
                onToggled: editor.toggle()
            }
            Item { Layout.fillWidth: true }
            Controls.ToolButton {
                id: more
                text: "More"
                Accessible.name: "More options"
                onClicked: menu.open()
                Controls.ToolTip.text: "Configuration file, privacy and credits"
                Controls.ToolTip.visible: hovered || visualFocus
                Controls.ToolTip.delay: Kirigami.Units.toolTipDelay
                Controls.Menu {
                    id: menu
                    x: more.width - width
                    y: -height
                    Controls.MenuItem {
                        text: "Open configuration file"
                        icon.name: "document-open"
                        onTriggered: editor.openConfig()
                    }
                    Controls.MenuItem {
                        text: "Privacy and credits"
                        icon.name: "help-about"
                        onTriggered: about.open()
                    }
                }
            }
        }
    }

    AboutPage {
        id: about
        parent: Controls.Overlay.overlay
    }
}
