pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Layouts
import org.kde.kirigami as Kirigami
import org.kde.kirigamiaddons.formcard as FormCard

FormCard.FormCardPage {
    id: root

    required property string profile
    readonly property bool on: !!editor.values[profile + "/enabled"]

    title: editor.label(profile)

    FormCard.FormCard {
        Layout.topMargin: Kirigami.Units.gridUnit

        FormCard.FormSwitchDelegate {
            text: "Read this application"
            checked: root.on
            onToggled: editor.set(root.profile + "/enabled", String(checked))
        }
    }

    FormCard.FormHeader {
        title: "Shortcuts"
    }
    FormCard.FormCard {
        enabled: root.on

        KeyDelegate {
            text: "Hold to look up"
            setting: root.profile + "/hold"
            chord: true
        }
        FormCard.FormDelegateSeparator {}
        KeyDelegate {
            text: "Show details"
            setting: root.profile + "/expand"
        }
        FormCard.FormDelegateSeparator {}
        KeyDelegate {
            text: "Copy screenshot"
            setting: root.profile + "/screenshot"
        }
        FormCard.FormDelegateSeparator {}
        NumberDelegate {
            text: "Hold before showing"
            setting: root.profile + "/delay_ms"
            unit: "ms"
            from: 0
            to: 1000
            stepSize: 50
        }
        FormCard.FormDelegateSeparator {}
        FormCard.FormSwitchDelegate {
            text: "Right-click shows details"
            description: "X11 applications and games. The application also receives the click."
            checked: !!editor.values[root.profile + "/right_click"]
            onToggled: editor.set(root.profile + "/right_click", String(checked))
        }
    }

    FormCard.FormHeader {
        title: "Reading"
    }
    FormCard.FormCard {
        enabled: root.on

        ChoiceDelegate {
            text: "Kind of text"
            setting: root.profile + "/mode"
            choices: [["auto", "Automatic"], ["game", "Game"], ["document", "Document"]]
        }
        FormCard.FormSwitchDelegate {
            visible: root.profile === "silver"
            text: "Prepare dialogue in advance"
            description: "Reads subtitles before you hold the key and sends them to Google Translate"
            checked: !!editor.values["silver/prefetch"]
            onToggled: editor.set("silver/prefetch", String(checked))
        }
    }

    FormCard.FormCard {
        visible: root.profile.startsWith("app:")
        Layout.topMargin: Kirigami.Units.gridUnit
        Layout.bottomMargin: Kirigami.Units.gridUnit

        FormCard.FormButtonDelegate {
            text: "Remove custom settings"
            icon.name: "edit-delete-remove"
            onClicked: {
                const id = root.profile;
                root.Kirigami.PageStack.pop();
                editor.remove(id);
            }
        }
    }
}
