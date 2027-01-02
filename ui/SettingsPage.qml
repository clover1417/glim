pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls as Controls
import QtQuick.Layouts

ColumnLayout {
    id: root
    property string profile: "default"
    readonly property bool global: profile === "default"
    readonly property string hold: editor.values[profile + "/hold"] ?? ""
    Layout.fillWidth: true
    spacing: Desktop.unit

    component Option: SettingRow {
        id: option
        required property string setting
        Controls.Switch {
            objectName: option.setting
            checked: !!editor.values[option.setting]
            onToggled: editor.set(option.setting, String(checked))
            Accessible.name: option.label
            Accessible.description: option.description
        }
    }

    SettingGroup {
        title: "Shortcuts"
        enabled: editor.editable
        SettingRow {
            label: lookup.label
            description: lookup.hint
            KeyDelegate {
                id: lookup
                label: "Hold to look up"
                setting: root.profile + "/hold"
                chord: true
            }
        }
        SettingRow {
            label: details.label
            description: details.hint
            KeyDelegate {
                id: details
                label: "Show details"
                setting: root.profile + "/expand"
                heldKey: root.hold
            }
        }
        SettingRow {
            label: screenshot.label
            description: screenshot.hint
            KeyDelegate {
                id: screenshot
                label: "Copy screenshot"
                setting: root.profile + "/screenshot"
                heldKey: root.hold
            }
        }
        SettingRow {
            label: delay.label
            NumberDelegate {
                id: delay
                setting: root.profile + "/delay_ms"
            }
        }
    }
    SettingGroup {
        title: "Reading"
        enabled: editor.editable
        SettingRow {
            label: recognition.label
            ChoiceDelegate {
                id: recognition
                label: "Text recognition"
                setting: root.profile + "/mode"
                choices: editor.specs.mode.choices.map(id =>
                    [id, ({auto: "Automatic", document: "Document", game: "Game"})[id]])
            }
        }
        Option {
            visible: Desktop.linux
            label: "Right-click for details"
            description: "X11 apps and games also receive the click."
            setting: root.profile + "/right_click"
        }
        Option {
            visible: editor.wayland && root.global
            label: "Read native Wayland windows"
            setting: "general/wayland"
        }
        Option {
            visible: root.global
            label: "Use Google Translate"
            description: editor.values["general/online"]
                ? "Sends English text to Google after local translation."
                : "Translation stays on this computer."
            setting: "general/online"
        }
        Option {
            visible: !root.global
            label: "Read in advance"
            setting: root.profile + "/prefetch"
            description: (editor.values[root.profile + "/mode"] === "game"
                ? "Read subtitles before you hold the shortcut."
                : "Read text under a stationary pointer before you hold the shortcut, where supported.")
                + (editor.values["general/online"] ? " Glim sends that text to Google Translate." : " Translation stays on this computer.")
        }
        SettingRow {
            visible: !root.global && !!editor.values[root.profile + "/prefetch"]
            label: interval.label
            NumberDelegate {
                id: interval
                setting: root.profile + "/interval_ms"
            }
        }
    }
    SettingGroup {
        visible: root.global
        title: "Startup"
        SettingRow {
            id: login
            label: Desktop.windows ? "Start Glim when I sign in"
                : Desktop.mac ? "Open Glim at login" : "Start Glim at login"
            description: editor.startupError || "Start the reader in the background."
            Controls.Switch {
                objectName: "startAtLogin"
                checked: editor.startup
                onToggled: editor.setStartup(checked)
                Accessible.name: login.label
                Accessible.description: login.description
            }
        }
    }
    SettingGroup {
        visible: root.global
        title: "Updates"
        SettingRow {
            id: reminders
            label: "Remind me about updates"
            description: "Check GitHub daily. No lookup text is sent."
            Controls.Switch {
                objectName: "updateReminders"
                checked: editor.updates.automatic
                onToggled: editor.updates.setAutomatic(checked)
                Accessible.name: reminders.label
                Accessible.description: reminders.description
            }
        }
        SettingRow {
            label: "Glim " + editor.updates.version
            description: editor.updates.status
            Controls.Button {
                objectName: "checkUpdates"
                text: editor.updates.checking ? "Checking…" : "Check for updates"
                enabled: !editor.updates.checking
                onClicked: editor.updates.check()
            }
        }
        SettingRow {
            visible: !!editor.updates.available
            label: "Glim " + editor.updates.available + " is available"
            Controls.Button {
                objectName: "downloadUpdate"
                text: "Update"
                onClicked: editor.updates.update()
            }
        }
    }
}
