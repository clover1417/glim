pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Layouts
import org.kde.kirigami as Kirigami
import org.kde.kirigamiaddons.formcard as FormCard

FormCard.FormCardPage {
    id: root

    readonly property var open: editor.apps.filter(name => !editor.profiles.includes("app:" + name))

    title: "Applications"
    Component.onCompleted: editor.listApps()

    FormCard.FormCard {
        Layout.topMargin: Kirigami.Units.gridUnit

        FormCard.FormSwitchDelegate {
            text: "Read all applications"
            description: checked ? "Except those turned off below" : "Only those turned on below"
            checked: !!editor.values["default/enabled"]
            onToggled: editor.set("default/enabled", String(checked))
        }
    }

    FormCard.FormHeader {
        title: "Custom settings"
    }
    FormCard.FormCard {
        Repeater {
            model: editor.profiles.filter(id => id !== "default")
            delegate: FormCard.FormButtonDelegate {
                required property string modelData

                text: editor.label(modelData)
                description: editor.values[modelData + "/enabled"] ? editor.values[modelData + "/hold"].replace(/\+/g, " + ") : "Off"
                onClicked: root.Kirigami.PageStack.push(Qt.resolvedUrl("ApplicationPage.qml"), {
                    profile: modelData
                })
            }
        }
    }

    FormCard.FormHeader {
        title: "Open now"
        visible: root.open.length > 0
    }
    FormCard.FormCard {
        visible: root.open.length > 0
        Layout.bottomMargin: Kirigami.Units.gridUnit

        Repeater {
            model: root.open
            delegate: FormCard.FormButtonDelegate {
                required property string modelData

                text: modelData
                icon.name: "list-add"
                onClicked: if (editor.add(modelData))
                    root.Kirigami.PageStack.push(Qt.resolvedUrl("ApplicationPage.qml"), {
                        profile: "app:" + modelData
                    })
            }
        }
    }
}
