pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls as Controls
import QtQuick.Layouts
import org.kde.kirigami as Kirigami

Kirigami.FormLayout {
    id: root

    property string profile: "default"
    readonly property string hold: editor.values[profile + "/hold"] ?? ""

    component Note: Controls.Label {
        Layout.fillWidth: true
        Layout.preferredWidth: recognition.implicitWidth
        wrapMode: Text.Wrap
    }

    component Option: RowLayout {
        id: option
        required property string setting
        required property string text
        property string help
        property string description: help
        spacing: Kirigami.Units.smallSpacing
        Controls.CheckBox {
            text: option.text
            checked: !!editor.values[option.setting]
            onToggled: editor.set(option.setting, String(checked))
            Accessible.description: option.description
        }
        Kirigami.ContextualHelpButton {
            icon.name: "help-about"
            visible: option.help.length > 0
            toolTipText: option.help
        }
    }

    Item {
        visible: root.profile === "default"
        Kirigami.FormData.isSection: true
        Kirigami.FormData.label: "Shortcuts"
    }
    KeyDelegate {
        id: lookup
        label: "Hold to look up"
        setting: root.profile + "/hold"
        chord: true
    }
    KeyDelegate {
        id: details
        label: "Show details"
        setting: root.profile + "/expand"
        heldKey: root.hold
    }
    KeyDelegate {
        id: screenshot
        label: "Copy screenshot"
        setting: root.profile + "/screenshot"
        heldKey: root.hold
    }
    Note {
        visible: text.length > 0
        text: lookup.hint || details.hint || screenshot.hint
    }
    NumberDelegate {
        setting: root.profile + "/delay_ms"
    }

    Item {
        visible: root.profile === "default"
        Kirigami.FormData.isSection: true
        Kirigami.FormData.label: "Reading"
    }
    ChoiceDelegate {
        id: recognition
        label: "Text recognition"
        setting: root.profile + "/mode"
        choices: editor.specs.mode.choices.map(id =>
            [id, ({auto: "Automatic", document: "Document", game: "Game"})[id]])
    }
    Option {
        visible: Qt.platform.os === "linux"
        text: "Right-click for details"
        help: "While holding the lookup shortcut in X11 windows and games, right-click to show details. The application also receives the click."
        setting: root.profile + "/right_click"
    }
    Option {
        visible: editor.wayland && root.profile === "default"
        text: "Read native Wayland windows"
        setting: "general/wayland"
    }
    Option {
        visible: root.profile === "default"
        text: "Use Google Translate"
        help: "Send English text to Google Translate after the local translation. Turn this off to keep all translation on this computer."
        setting: "general/online"
    }
    Option {
        visible: root.profile.startsWith("app:")
        text: "Read in advance"
        setting: root.profile + "/prefetch"
        description: advanceNote.text
    }
    Note {
        id: advanceNote
        visible: root.profile.startsWith("app:")
        text: (editor.values[root.profile + "/mode"] === "game"
            ? "When enabled, Glim reads the subtitle area before you hold the shortcut."
            : "When enabled, Glim reads text under a stationary pointer before you hold the shortcut, where supported.")
            + (editor.values["general/online"] ? " Glim sends that text to Google Translate." : " Translation stays on this computer.")
    }
    NumberDelegate {
        visible: root.profile.startsWith("app:") && !!editor.values[root.profile + "/prefetch"]
        setting: root.profile + "/interval_ms"
    }
}
