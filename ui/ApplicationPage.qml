import QtQuick
import QtQuick.Controls as Controls
import QtQuick.Layouts
import org.kde.kirigami as Kirigami

ColumnLayout {
    id: root
    required property string profile
    readonly property bool protectedApp: editor.excluded(profile)
    readonly property bool on: !!editor.values[profile + "/enabled"]
    signal back()
    spacing: Desktop.gap

    function focusBack() {
        backButton.forceActiveFocus(Qt.TabFocusReason);
    }
    onProfileChanged: confirm.close()
    Shortcut {
        enabled: root.visible && !confirm.visible
        sequences: ["Alt+Left", "Escape"]
        onActivated: root.back()
    }
    RowLayout {
        Layout.fillWidth: true
        Controls.ToolButton {
            id: backButton
            icon.name: Desktop.linux ? "go-previous" : ""
            icon.source: "back.svg"
            text: "Applications"
            onClicked: root.back()
        }
        Controls.Label {
            Layout.fillWidth: true
            text: editor.label(root.profile)
            font.weight: Font.DemiBold
            textFormat: Text.PlainText
            elide: Text.ElideMiddle
        }
    }
    Controls.CheckBox {
        visible: !root.protectedApp || root.on
        text: "Read this application"
        checked: root.on
        onToggled: editor.set(root.profile + "/enabled", String(checked))
    }
    Controls.Label {
        Layout.fillWidth: true
        visible: root.protectedApp
        text: "This application is excluded by default to protect sensitive text."
        wrapMode: Text.Wrap
    }
    Controls.Button {
        visible: root.protectedApp && !root.on
        text: "Enable lookups…"
        objectName: "enableProtected"
        onClicked: confirm.ask(true)
    }
    SettingsPage {
        Layout.fillWidth: true
        visible: root.on
        profile: root.profile
    }
    Controls.Button {
        visible: editor.overrides.includes(root.profile)
        Layout.topMargin: Kirigami.Units.largeSpacing
        text: root.protectedApp ? "Restore default exclusion" : "Remove profile"
        onClicked: confirm.ask(false)
    }
    Controls.Dialog {
        id: confirm
        objectName: "confirmProfileChange"
        property bool enabling
        function ask(enable) {
            enabling = enable;
            open();
        }
        parent: Controls.Overlay.overlay
        anchors.centerIn: parent
        width: Math.min(parent.width - Kirigami.Units.gridUnit * 2, Kirigami.Units.gridUnit * 22)
        modal: true
        title: enabling ? "Enable lookups?" : root.protectedApp ? "Restore default exclusion?" : "Remove profile?"
        standardButtons: Controls.Dialog.Cancel | Controls.Dialog.Ok
        onAccepted: {
            if (enabling)
                editor.set(root.profile + "/enabled", "true");
            else if (editor.remove(root.profile))
                root.back();
        }
        contentItem: Controls.Label {
            wrapMode: Text.Wrap
            textFormat: Text.PlainText
            text: !confirm.visible ? "" : confirm.enabling
                ? "Glim will be able to read sensitive text in " + editor.label(root.profile) + "."
                  + (editor.values["general/online"] ? " English text will be sent to Google Translate." : "")
                : "Custom settings for " + editor.label(root.profile) + " will be removed. "
                  + (root.protectedApp || !editor.values["default/enabled"] ? "Lookup will be off." : "Lookup will use the shared settings.")
        }
    }
}
