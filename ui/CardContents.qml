pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls as Controls
import QtQuick.Layouts

ColumnLayout {
    id: root
    property bool details: false
    signal done()
    readonly property string view: details ? "details" : "compact"
    readonly property string key: "widget/" + view
    readonly property var selected: (editor.values[key] ?? "").split(",").filter(Boolean)
    readonly property var available: editor.fields.filter(field => !selected.includes(field.key))
    readonly property string defaults: editor.fields.filter(field => field[view]).map(field => field.key).join(",")
    Layout.fillWidth: true
    spacing: Desktop.gap

    function focusHeader() {
        back.forceActiveFocus(Qt.TabFocusReason);
    }
    function save(fields, position, direction = 0) {
        if (!fields.length || !editor.set(key, fields.join(",")))
            return;
        Qt.callLater(() => {
            if (!root.visible)
                return;
            const row = shown.itemAt(Math.min(position, shown.count - 1));
            if (row)
                row.focusControl(direction);
        });
    }
    function move(index, offset) {
        const fields = selected.slice();
        const item = fields.splice(index, 1)[0];
        if (offset)
            fields.splice(index + offset, 0, item);
        save(fields, index + offset, offset);
    }
    RowLayout {
        Layout.fillWidth: true
        Controls.ToolButton {
            id: back
            objectName: "finishLayout"
            icon.source: "back.svg"
            text: "Appearance"
            onClicked: root.done()
        }
        Item { Layout.fillWidth: true }
        Controls.Button {
            objectName: "resetLayout"
            text: "Reset"
            Accessible.name: "Reset " + (root.details ? "details" : "quick lookup")
            enabled: root.selected.join(",") !== root.defaults
            onClicked: root.save(root.defaults.split(","), 0)
        }
    }
    SettingGroup {
        title: root.details ? "Details" : "Quick lookup"
        Repeater {
            id: shown
            model: root.visible ? root.selected : []
            delegate: SettingRow {
                id: row
                objectName: "field-" + modelData
                required property string modelData
                required property int index
                label: editor.fields.find(field => field.key === row.modelData)?.label ?? ""
                function focusControl(direction) {
                    const control = direction > 0 ? down : direction < 0 ? up : up.enabled ? up : down;
                    (control.enabled ? control : row).forceActiveFocus(Qt.TabFocusReason);
                }
                IconAction {
                    id: up
                    objectName: "up-" + row.modelData
                    label: "Move " + row.label + " up"
                    image: "up.svg"
                    enabled: row.index > 0
                    onClicked: root.move(row.index, -1)
                }
                IconAction {
                    id: down
                    objectName: "down-" + row.modelData
                    label: "Move " + row.label + " down"
                    image: "down.svg"
                    enabled: row.index < shown.count - 1
                    onClicked: root.move(row.index, 1)
                }
                IconAction {
                    objectName: "hide-" + row.modelData
                    label: "Hide " + row.label
                    image: "remove.svg"
                    enabled: shown.count > 1
                    onClicked: root.move(row.index, 0)
                }
            }
        }
    }
    Controls.Label {
        Layout.fillWidth: true
        wrapMode: Text.Wrap
        opacity: 0.8
        text: "Fields appear when the lookup has a value for them."
    }
    SettingGroup {
        title: "Add to card"
        visible: root.available.length > 0
        Layout.topMargin: Desktop.gap
        Repeater {
            model: root.visible ? root.available : []
            delegate: SettingRow {
                id: extra
                required property var modelData
                label: modelData.label
                IconAction {
                    objectName: "add-" + extra.modelData.key
                    label: "Add " + extra.label
                    image: "add.svg"
                    onClicked: root.save(root.selected.concat(extra.modelData.key), root.selected.length)
                }
            }
        }
    }
}
