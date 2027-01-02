import QtQuick
import QtQuick.Controls as Controls
import QtQuick.Layouts

Controls.ComboBox {
    required property string setting
    required property string label
    required property var choices

    Accessible.name: label
    model: choices.map(choice => choice[1])
    currentIndex: choices.findIndex(choice => choice[0] === editor.values[setting])
    displayText: currentIndex < 0 ? editor.values[setting] ?? "" : currentText
    onActivated: index => editor.set(setting, choices[index][0])
    implicitWidth: Desktop.fieldWidth
}
