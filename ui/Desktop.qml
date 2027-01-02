pragma Singleton
import QtQuick
import org.kde.kirigami as Kirigami

QtObject {
    readonly property string platform: Qt.platform.os
    readonly property bool mac: platform === "osx"
    readonly property bool windows: platform === "windows"
    readonly property bool linux: platform === "linux"
    readonly property int unit: Kirigami.Units.gridUnit
    readonly property int small: Kirigami.Units.smallSpacing
    readonly property int gap: Kirigami.Units.largeSpacing
    readonly property int inset: windows ? unit + gap : unit
    readonly property int rowPad: windows ? gap + small : mac ? small : gap
    readonly property int radius: windows ? Kirigami.Units.cornerRadius : gap + small / 2
    readonly property int fieldWidth: unit * (linux ? 8 : 10)
    readonly property int sidebarWidth: unit * 11
    readonly property int formWidth: unit * (windows ? 33 : mac ? 29 : 27)
    readonly property int previewWidth: unit * 20
    readonly property int minForm: unit * (windows ? 23 : 20)
    readonly property int minWindow: unit * 20
    readonly property int line: 1
    readonly property int iconSize: Kirigami.Units.iconSizes.smallMedium
    readonly property int duration: Kirigami.Units.shortDuration
    readonly property var pages: ["Lookup", "Appearance", "Applications"]
    readonly property var icons: ["search", "paint", "apps"]

    function keys(value) {
        if (mac)
            return value.replace(/\bAlt\b/g, "Option").replace(/\bMeta\b/g, "Command").replace(/\bCtrl\b/g, "Control");
        return windows ? value.replace(/\bMeta\b/g, "Win") : value;
    }
    function surface(item) {
        return linux ? Qt.tint(item.palette.window, Qt.alpha(item.palette.base, 0.42)) : item.palette.window;
    }
    function divider(item) {
        return Qt.alpha(item.palette.windowText, linux ? 0.11 : 0.16);
    }
}
