pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls as Controls
import QtQuick.Layouts
import QtQuick.Controls.impl as Impl
import org.kde.kirigami as Kirigami

StackLayout {
    id: root
    property string profile
    readonly property string query: search.text.trim()
    readonly property var labels: editor.profiles.filter(id => id !== "default").map(id => editor.label(id).toLowerCase())
    readonly property var available: editor.apps.filter(name => !labels.includes(name.toLowerCase()) && matches(name))
    readonly property var configured: editor.profiles.filter(id => id !== "default" && matches(editor.label(id)))
    readonly property var exclusions: configured.filter(id => editor.excluded(id) && !editor.values[id + "/enabled"])
    readonly property string openMatch: available.find(name => name.toLowerCase() === query.toLowerCase()) ?? ""
    readonly property bool canAdd: query.length > 0 && !labels.includes(query.toLowerCase()) && editor.validApp(query)
    currentIndex: profile ? 1 : 0

    function matches(name) {
        return name.toLowerCase().includes(query.toLowerCase());
    }
    function add(name) {
        if (editor.add(name, transfer.checked)) {
            transfer.checked = false;
            search.clear();
            profile = "app:" + name;
        }
    }
    onVisibleChanged: if (visible) editor.listApps()
    onQueryChanged: chooser.toTop()
    onProfileChanged: {
        if (!visible)
            return;
        if (profile) {
            detail.toTop();
            application.focusBack();
        } else {
            search.forceActiveFocus(Qt.BacktabFocusReason);
            search.selectAll();
        }
    }
    Connections {
        target: editor
        function onChanged() {
            if (root.profile && !editor.profiles.includes(root.profile))
                root.profile = "";
        }
    }

    component AppRow: Controls.ItemDelegate {
        id: row
        focusPolicy: Qt.StrongFocus
        required property string modelData
        property bool newApp: false
        readonly property bool protectedApp: !newApp && editor.excluded(modelData)
        readonly property string name: newApp ? modelData : editor.label(modelData)
        readonly property bool reading: !!editor.values[modelData + "/enabled"]
        Layout.fillWidth: true
        text: name
        Accessible.name: newApp ? "Add " + name : name
        Keys.onReturnPressed: clicked()
        Keys.onEnterPressed: clicked()
        onClicked: {
            if (newApp)
                root.add(modelData);
            else
                root.profile = modelData;
        }
        contentItem: RowLayout {
            spacing: Kirigami.Units.largeSpacing
            Kirigami.Icon {
                Layout.preferredWidth: Kirigami.Units.iconSizes.smallMedium
                Layout.preferredHeight: Layout.preferredWidth
                source: Desktop.linux && /^[\w.-]+$/.test(row.name) ? row.name : ""
                fallback: ""
                visible: valid && status === Kirigami.Icon.Ready
            }
            Controls.Label {
                Layout.fillWidth: true
                text: row.text
                textFormat: Text.PlainText
                elide: Text.ElideMiddle
            }
            Controls.Label {
                visible: row.protectedApp
                text: row.reading ? "Enabled" : "Excluded"
            }
            Controls.Switch {
                objectName: row.modelData + "/enabled"
                visible: !row.newApp && !row.protectedApp
                checked: row.reading
                Accessible.name: "Look up words in " + row.name
                onToggled: editor.set(row.modelData + "/enabled", String(checked))
            }
            Impl.IconImage {
                Layout.preferredWidth: Desktop.unit
                Layout.preferredHeight: Layout.preferredWidth
                source: row.newApp ? Qt.resolvedUrl("add.svg") : Qt.resolvedUrl("next.svg")
                color: row.palette.windowText
            }
        }
    }

    PageScroll {
        id: chooser
        SettingRow {
            id: defaults
            label: "Read applications without a profile"
            Controls.Switch {
                Accessible.name: defaults.label
                checked: !!editor.values["default/enabled"]
                onToggled: editor.set("default/enabled", String(checked))
            }
        }
        RowLayout {
            Layout.fillWidth: true
            Layout.topMargin: Kirigami.Units.largeSpacing
            Layout.bottomMargin: Kirigami.Units.smallSpacing
            Kirigami.SearchField {
                id: search
                autoAccept: false
                Layout.fillWidth: true
                placeholderText: "Find an app or enter its ID"
                Accessible.name: placeholderText
                onAccepted: {
                    if (!root.query)
                        return;
                    const match = root.configured.find(id => editor.label(id).toLowerCase() === root.query.toLowerCase());
                    if (match)
                        root.profile = match;
                    else if (root.openMatch)
                        root.add(root.openMatch);
                    else if (root.configured.length === 1 && !root.available.length)
                        root.profile = root.configured[0];
                    else if (root.canAdd && !root.configured.length && !root.available.length)
                        root.add(root.query);
                }
            }
            Controls.ToolButton {
                icon.name: Desktop.linux ? "view-refresh" : ""
                icon.source: "refresh.svg"
                text: "Refresh"
                onClicked: editor.listApps()
            }
        }
        Controls.CheckBox {
            id: transfer
            objectName: "transfer"
            visible: editor.canImport && (root.canAdd || root.available.length > 0)
            text: "Use my old profile for the next app I add"
            onVisibleChanged: if (!visible) checked = false
        }
        Controls.Label {
            visible: transfer.visible && transfer.checked
            Layout.fillWidth: true
            wrapMode: Text.Wrap
            text: "Move the saved shortcuts and reading settings to this app. Advance reading will stay off."
        }
        Controls.Label {
            Layout.fillWidth: true
            visible: root.query && !root.canAdd && !root.configured.length && !root.available.length
            text: "Enter a valid application ID without brackets, slashes or asterisks."
            wrapMode: Text.Wrap
        }
        Repeater {
            model: root.configured.filter(id => !root.exclusions.includes(id))
            delegate: AppRow {}
        }
        Controls.ItemDelegate {
            id: disclosure
            focusPolicy: Qt.StrongFocus
            property bool expanded: false
            visible: !root.query && root.exclusions.length > 0
            Layout.fillWidth: true
            icon.name: Desktop.linux ? (expanded ? "go-down" : "go-next") : ""
            icon.source: expanded ? "down.svg" : "next.svg"
            icon.color: palette.windowText
            text: "Default exclusions (" + root.exclusions.length + ")"
            Component.onCompleted: {
                if ("expanded" in Accessible)
                    Accessible.expanded = Qt.binding(() => disclosure.expanded);
                else
                    Accessible.description = Qt.binding(() => disclosure.expanded ? "Expanded" : "Collapsed");
            }
            onClicked: expanded = !expanded
            Keys.onReturnPressed: clicked()
        }
        Repeater {
            model: root.query || disclosure.expanded ? root.exclusions : []
            delegate: AppRow {}
        }
        Controls.Label {
            Layout.topMargin: Kirigami.Units.largeSpacing
            visible: root.available.length > 0
            font.weight: Font.DemiBold
            text: "Open now"
        }
        Repeater {
            model: root.available
            delegate: AppRow { newApp: true }
        }
        AppRow {
            visible: root.canAdd && !root.openMatch
            newApp: true
            modelData: root.query
            text: "Add profile for " + root.query
            Accessible.name: text
        }
    }
    PageScroll {
        id: detail
        ApplicationPage {
            id: application
            Layout.fillWidth: true
            profile: root.profile
            onBack: root.profile = ""
        }
    }
}
