import QtQuick
import QtQuick.Controls as Controls
import QtQuick.Layouts
import org.kde.kirigamiaddons.formcard as FormCard

FormCard.AbstractFormDelegate {
    id: root

    required property string setting
    property string unit
    property alias from: box.from
    property alias to: box.to
    property alias stepSize: box.stepSize

    background: null
    focusPolicy: Qt.NoFocus
    contentItem: RowLayout {
        Controls.Label {
            text: root.text
            elide: Text.ElideRight
            Layout.fillWidth: true
        }
        Controls.SpinBox {
            id: box
            editable: true
            value: editor.values[root.setting] ?? from
            textFromValue: value => value + " " + root.unit
            valueFromText: text => parseInt(text) || from
            onValueModified: editor.set(root.setting, String(value))
            Accessible.name: root.text
        }
    }
}
