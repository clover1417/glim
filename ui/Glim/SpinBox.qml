import QtQuick
import QtQuick.Controls.Fusion as Fusion
import ".."

Fusion.SpinBox {
    id: box
    implicitHeight: Math.max(Desktop.unit + Desktop.gap + Desktop.small, implicitContentHeight + Desktop.small * 2)
    leftPadding: Desktop.gap
    background: Surface { control: box }
}
