import QtQuick
import QtQuick.Controls as Controls
import QtQuick.Layouts
import org.kde.kirigami as Kirigami

Controls.ComboBox {
    required property string setting
    required property string label
    required property var choices

    Kirigami.FormData.label: label + ":"
    Accessible.name: label
    model: choices.map(choice => choice[1])
    currentIndex: choices.findIndex(choice => choice[0] === editor.values[setting])
    displayText: currentIndex < 0 ? editor.values[setting] ?? "" : currentText
    onActivated: index => editor.set(setting, choices[index][0])
    implicitWidth: Kirigami.Units.gridUnit * 10
}
