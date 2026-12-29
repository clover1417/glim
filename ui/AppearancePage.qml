pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls as Controls
import QtQuick.Layouts
import QtQuick.Dialogs
import org.kde.kirigami as Kirigami

PageScroll {
    Kirigami.FormLayout {
        RowLayout {
            Kirigami.FormData.label: "Font:"
            ChoiceDelegate {
                label: "Font"
                setting: "widget/font"
                choices: editor.fonts.map(name => [name, name])
            }
            NumberDelegate {
                setting: "widget/size"
            }
        }
        NumberDelegate {
            setting: "widget/width"
        }
        NumberDelegate {
            setting: "widget/scale"
        }
        ChoiceDelegate {
            label: "Position"
            setting: "widget/position"
            choices: editor.specs.position.choices.map(id =>
                [id, ({auto: "Automatic", above: "Above pointer", below: "Below pointer"})[id]])
        }
        NumberDelegate {
            setting: "widget/margin"
        }
        RowLayout {
            Kirigami.FormData.label: "Colors:"
            spacing: Kirigami.Units.smallSpacing
            Repeater {
                model: [["accent", "Meaning"], ["foreground", "Text"], ["muted", "Source"], ["background", "Background"]]
                delegate: Controls.ToolButton {
                    id: swatch
                    required property var modelData
                    readonly property string value: editor.values["widget/" + modelData[0]]
                    display: Controls.AbstractButton.IconOnly
                    text: modelData[1] + " color"
                    Accessible.name: text + ": " + value
                    Controls.ToolTip.text: Accessible.name
                    Controls.ToolTip.visible: hovered || visualFocus
                    onClicked: {
                        picker.role = modelData[0];
                        picker.title = text;
                        picker.selectedColor = value;
                        picker.open();
                    }
                    contentItem: Item {
                        implicitWidth: Kirigami.Units.iconSizes.smallMedium
                        implicitHeight: implicitWidth
                        Rectangle {
                            anchors.centerIn: parent
                            width: parent.implicitWidth
                            height: width
                            color: swatch.value
                            border.color: Qt.alpha(Kirigami.Theme.textColor, 0.3)
                        }
                    }
                }
            }
            Controls.ToolButton {
                text: "Reset colors"
                icon.name: "edit-undo"
                onClicked: editor.resetColors()
            }
        }
    }
    ColorDialog {
        id: picker
        property string role
        onAccepted: editor.setColor(role, selectedColor)
    }
}
