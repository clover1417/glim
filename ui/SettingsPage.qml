pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Layouts
import org.kde.kirigami as Kirigami
import org.kde.kirigamiaddons.formcard as FormCard

FormCard.FormCardPage {
    id: root

    readonly property var values: editor.values

    title: "Settings"

    Kirigami.InlineMessage {
        Layout.fillWidth: true
        Layout.margins: Kirigami.Units.largeSpacing
        type: Kirigami.MessageType.Error
        text: editor.error || editor.runtime.warning || editor.runtime.screenshot_error || ""
        visible: text.length > 0
    }

    Kirigami.InlineMessage {
        Layout.fillWidth: true
        Layout.margins: Kirigami.Units.largeSpacing
        text: editor.runtime.notice || ""
        visible: text.length > 0
    }

    PreviewStrip {
        Layout.fillWidth: true
        Layout.topMargin: Kirigami.Units.largeSpacing
    }

    FormCard.FormCard {
        Layout.topMargin: Kirigami.Units.largeSpacing

        FormCard.FormSwitchDelegate {
            text: "Look up words"
            checked: !!editor.runtime.enabled
            onToggled: editor.toggle()
        }
    }

    FormCard.FormHeader {
        title: "Shortcuts"
    }
    FormCard.FormCard {
        KeyDelegate {
            text: "Hold to look up"
            setting: "default/hold"
            chord: true
        }
        FormCard.FormDelegateSeparator {}
        KeyDelegate {
            text: "Show details"
            setting: "default/expand"
        }
        FormCard.FormDelegateSeparator {}
        KeyDelegate {
            text: "Copy screenshot"
            setting: "default/screenshot"
        }
        FormCard.FormDelegateSeparator {}
        NumberDelegate {
            text: "Hold before showing"
            setting: "default/delay_ms"
            unit: "ms"
            from: 0
            to: 1000
            stepSize: 50
        }
        FormCard.FormDelegateSeparator {}
        FormCard.FormButtonDelegate {
            text: "Applications"
            description: {
                const off = editor.profiles.filter(id => !root.values[id + "/enabled"]).length;
                return off ? off + (off === 1 ? " application excluded" : " applications excluded") : "";
            }
            onClicked: root.Kirigami.PageStack.push(Qt.resolvedUrl("ApplicationsPage.qml"))
        }
    }

    FormCard.FormHeader {
        title: "Card"
    }
    FormCard.FormCard {
        ChoiceDelegate {
            text: "Font"
            setting: "widget/font"
            choices: editor.fonts.map(name => [name, name])
        }
        FormCard.FormDelegateSeparator {}
        NumberDelegate {
            text: "Text size"
            setting: "widget/size"
            unit: "px"
            from: 12
            to: 26
        }
        FormCard.FormDelegateSeparator {}
        NumberDelegate {
            text: "Maximum width"
            setting: "widget/width"
            unit: "px"
            from: 260
            to: 640
            stepSize: 20
        }
        FormCard.FormDelegateSeparator {}
        ChoiceDelegate {
            text: "Position"
            setting: "widget/position"
            choices: [["auto", "Automatic"], ["above", "Above the pointer"], ["below", "Below the pointer"]]
        }
        FormCard.FormDelegateSeparator {}
        NumberDelegate {
            text: "Distance from pointer"
            setting: "widget/margin"
            unit: "px"
            from: 8
            to: 80
            stepSize: 2
        }
    }

    FormCard.FormHeader {
        title: "Colors"
    }
    FormCard.FormCard {
        Repeater {
            model: [["widget/accent", "Meaning"], ["widget/foreground", "Text"], ["widget/muted", "English phrase"], ["widget/background", "Background"]]
            delegate: FormCard.FormColorDelegate {
                required property var modelData

                text: modelData[1]
                color: root.values[modelData[0]]
                onColorChanged: {
                    if (Qt.colorEqual(color, root.values[modelData[0]]))
                        return;
                    editor.set(modelData[0], color.toString());
                    // Shows the previous color again when the new one is too hard to read.
                    color = Qt.binding(() => root.values[modelData[0]]);
                }
            }
        }
    }

    FormCard.FormCard {
        Layout.topMargin: Kirigami.Units.gridUnit
        Layout.bottomMargin: Kirigami.Units.gridUnit

        FormCard.FormButtonDelegate {
            text: "Open configuration file"
            icon.name: "document-edit"
            onClicked: editor.openConfig()
        }
        FormCard.FormDelegateSeparator {}
        FormCard.FormButtonDelegate {
            text: "Privacy and credits"
            icon.name: "help-about"
            onClicked: root.Kirigami.PageStack.push(Qt.resolvedUrl("AboutPage.qml"))
        }
    }
}
