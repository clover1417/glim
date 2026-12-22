import QtQuick
import QtQuick.Controls as Controls
import QtQuick.Layouts
import org.kde.kirigami as Kirigami
import org.kde.kirigamiaddons.formcard as FormCard

FormCard.AbstractFormDelegate {
    id: root

    required property string setting
    // Pairs of stored value and label.
    required property var choices

    background: null
    focusPolicy: Qt.NoFocus
    contentItem: RowLayout {
        Controls.Label {
            text: root.text
            elide: Text.ElideRight
            Layout.fillWidth: true
        }
        Controls.ComboBox {
            model: root.choices.map(choice => choice[1])
            currentIndex: root.choices.findIndex(choice => choice[0] === editor.values[root.setting])
            onActivated: index => editor.set(root.setting, root.choices[index][0])
            Accessible.name: root.text
            Layout.preferredWidth: Kirigami.Units.gridUnit * 11
        }
    }
}
