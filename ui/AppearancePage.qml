pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls as Controls
import QtQuick.Layouts
import QtQuick.Dialogs

PageScroll {
    id: root
    property bool editing: false
    readonly property bool editingDetails: editing && contents.details
    function customize(details) {
        contents.details = details;
        editing = true;
        toTop();
        contents.focusHeader();
    }
    CardContents {
        id: contents
        visible: root.editing
        onDone: {
            root.editing = false;
            root.toTop();
            (details ? editDetails : editQuick).forceActiveFocus(Qt.BacktabFocusReason);
        }
        Keys.onEscapePressed: done()
    }
    ColumnLayout {
        visible: !root.editing
        Layout.fillWidth: true
        spacing: Desktop.unit

        SettingGroup {
            title: "Card contents"
            SettingRow {
                label: "Quick lookup"
                description: Desktop.keys(editor.values["default/hold"] ?? "")
                Controls.Button {
                    id: editQuick
                    objectName: "editQuick"
                    text: "Customize…"
                    Accessible.name: "Customize quick lookup"
                    onClicked: root.customize(false)
                }
            }
            SettingRow {
                label: "Details"
                description: Desktop.keys((editor.values["default/hold"] ?? "") + "+" + (editor.values["default/expand"] ?? ""))
                Controls.Button {
                    id: editDetails
                    objectName: "editDetails"
                    text: "Customize…"
                    Accessible.name: "Customize details"
                    onClicked: root.customize(true)
                }
            }
        }
        SettingGroup {
            title: "Text and size"
            SettingRow {
                label: family.label
                ChoiceDelegate {
                    id: family
                    label: "Font"
                    setting: "widget/font"
                    choices: editor.fonts.map(name => [name, name])
                }
            }
            SettingRow {
                label: size.label
                NumberDelegate {
                    id: size
                    setting: "widget/size"
                }
            }
            SettingRow {
                label: widthField.label
                NumberDelegate {
                    id: widthField
                    setting: "widget/width"
                }
            }
            SettingRow {
                label: scaleField.label
                NumberDelegate {
                    id: scaleField
                    setting: "widget/scale"
                }
            }
        }
        SettingGroup {
            title: "Placement"
            SettingRow {
                label: placement.label
                ChoiceDelegate {
                    id: placement
                    label: "Position"
                    setting: "widget/position"
                    choices: editor.specs.position.choices.map(id =>
                        [id, ({auto: "Automatic", above: "Above pointer", below: "Below pointer"})[id]])
                }
            }
            SettingRow {
                label: distance.label
                NumberDelegate {
                    id: distance
                    setting: "widget/margin"
                }
            }
        }
        SettingGroup {
            title: "Colors"
            Repeater {
                model: [["accent", "Meaning"], ["foreground", "Text"], ["muted", "Source"], ["background", "Background"]]
                delegate: SettingRow {
                    id: colorRow
                    required property var modelData
                    readonly property string role: modelData[0]
                    readonly property string value: editor.values["widget/" + role]
                    label: modelData[1]
                    Controls.Button {
                        id: swatch
                        text: colorRow.value.toUpperCase()
                        font.capitalization: Font.MixedCase
                        Accessible.name: colorRow.label + " color: " + text
                        Layout.minimumWidth: Desktop.fieldWidth
                        leftPadding: sample.width + Desktop.gap * 2
                        Rectangle {
                            id: sample
                            anchors.left: parent.left
                            anchors.leftMargin: Desktop.gap
                            anchors.verticalCenter: parent.verticalCenter
                            width: Desktop.iconSize
                            height: width
                            color: colorRow.value
                            border.color: Desktop.divider(swatch)
                            radius: Desktop.small
                        }
                        onClicked: {
                            picker.role = colorRow.role;
                            picker.title = colorRow.label + " color";
                            picker.selectedColor = colorRow.value;
                            picker.open();
                        }
                    }
                }
            }
        }
        Controls.Button {
            text: "Reset colors"
            Layout.alignment: Qt.AlignRight
            onClicked: editor.resetColors()
        }
    }
    ColorDialog {
        id: picker
        property string role
        onAccepted: editor.setColor(role, selectedColor)
    }
}
