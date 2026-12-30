import QtQuick
import QtQuick.Controls as Controls
import QtQuick.Layouts
import org.kde.kirigami as Kirigami

Controls.SpinBox {
    required property string setting
    readonly property var spec: editor.specs[setting.split("/").pop()]
    readonly property string label: spec.label
    readonly property string unit: spec.unit
    readonly property int factor: spec.factor

    from: spec.minimum
    to: spec.maximum
    stepSize: spec.step

    Kirigami.FormData.label: label + ":"
    Accessible.name: label
    editable: true
    value: Math.round((editor.values[setting] ?? from / factor) * factor)
    textFromValue: amount => amount + " " + unit
    valueFromText: input => isNaN(parseInt(input)) ? value : parseInt(input)
    onValueModified: editor.set(setting, String(value / factor))
    Layout.minimumWidth: Kirigami.Units.gridUnit * 6
}
