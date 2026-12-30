import QtQuick
import org.kde.kirigami as Kirigami
import QtTest
import "../../ui"

Item {
    width: 576
    height: 400

    QtObject {
        id: editor
        property var apps: ["firefox"]
        property var profiles: ["default", "app:Writer"]
        property var values: ({ "default/enabled": true, "app:Writer/enabled": false })
        property int revision: 0
        property bool wayland: false
        property bool canImport: false
        property bool imported: false
        property var fonts: ["Noto Sans"]
        function sizeSpec(label) {
            return { label, unit: "px", factor: 1, minimum: 1, maximum: 640, step: 1 };
        }
        property var specs: ({
            position: { choices: ["auto", "above", "below"] },
            size: sizeSpec("Text size"),
            width: sizeSpec("Maximum width"),
            scale: sizeSpec("Scale"),
            margin: sizeSpec("Pointer distance"),
            mode: { choices: ["auto", "game", "document"] },
            delay_ms: { label: "Hold delay", unit: "ms", factor: 1, minimum: 0, maximum: 1000, step: 50 },
            interval_ms: { label: "Scan interval", unit: "ms", factor: 1, minimum: 200, maximum: 3000, step: 20 }
        })
        property var added: []
        signal changed()
        function listApps() {}
        function set(key, value) {
            values = Object.assign({}, values, { [key]: value === "true" });
            changed();
            return true;
        }
        function label(id) { return id.slice(4); }
        function excluded(id) { return id === "app:KeePass"; }
        property var overrides: []
        function validApp(name) { return !profiles.includes("app:" + name); }
        function add(name, transfer) {
            imported = transfer;
            added = added.concat(name);
            profiles = profiles.concat("app:" + name);
            changed();
            return true;
        }
    }

    ApplicationsPage {
        id: page
        anchors.fill: parent
    }

    Component {
        id: appearance
        AppearancePage {}
    }
    Component {
        id: settings
        SettingsPage {}
    }
    TestCase {
        name: "Applications"
        when: windowShown

        function init() {
            editor.profiles = ["default", "app:Writer"];
            editor.values = { "default/enabled": true, "app:Writer/enabled": false };
            editor.added = [];
            editor.canImport = false;
            editor.imported = false;
            page.profile = "";
            keyClick(Qt.Key_F, Qt.ControlModifier);
            keyClick(Qt.Key_A, Qt.ControlModifier);
            keyClick(Qt.Key_Backspace);
        }
        function test_desktop_form_data() {
            return [
                { tag: "lookup", profile: "default" },
                { tag: "app", profile: "app:Writer" }
            ];
        }
        function test_desktop_form(data) {
            editor.values = { [data.profile + "/mode"]: "auto", "general/online": true };
            const form = createTemporaryObject(settings, page.parent, {
                width: page.width, profile: data.profile
            });
            verify(form);
            waitForRendering(form);
            compare(form.wideMode, true);
            compare(form.implicitWidth <= page.width, true);
        }
        function test_narrow_appearance() {
            editor.values = {
                "widget/font": "Noto Sans", "widget/position": "auto",
                "widget/accent": "blue", "widget/foreground": "black",
                "widget/muted": "gray", "widget/background": "white"
            };
            const form = createTemporaryObject(appearance, page.parent, {
                width: Kirigami.Units.gridUnit * 20, height: page.height
            });
            verify(form);
            waitForRendering(form);
            const controls = {};
            function collect(item) {
                if (item.setting)
                    controls[item.setting] = item;
                else
                    for (const child of item.children)
                        collect(child);
            }
            collect(form);
            tryVerify(() => {
                const bounds = {};
                for (const [key, item] of Object.entries(controls)) {
                    const rect = item.mapToItem(form, 0, 0, item.width, item.height);
                    if (!rect.width || rect.x < 0 || rect.x + rect.width > form.width)
                        return false;
                    bounds[key] = rect;
                }
                const position = bounds["widget/position"];
                const font = bounds["widget/font"];
                return bounds["widget/margin"].y >= position.y + position.height
                    && bounds["widget/size"].x >= font.x + font.width;
            }, 1000, "Font and size fit together and pointer distance has a separate row");
        }
        function test_manual_id_and_back() {
            keyClick(Qt.Key_Z);
            keyClick(Qt.Key_Return);
            compare(editor.added, ["z"]);
            compare(page.profile, "app:z");
            keyClick(Qt.Key_Escape);
            compare(page.profile, "");
            page.profile = "app:Writer";
            keyClick(Qt.Key_Left, Qt.AltModifier);
            compare(page.profile, "");
        }
        function test_import_only_on_request() {
            editor.canImport = true;
            const transfer = findChild(page, "transfer");
            verify(transfer.visible && !transfer.checked);
            waitForRendering(page);
            mouseClick(transfer);
            page.add("Studio");
            verify(editor.imported);
            verify(!transfer.checked);
        }
        function test_toggle_in_list() {
            waitForRendering(page);
            const toggle = findChild(page, "app:Writer/enabled");
            verify(toggle && toggle.visible);
            mouseClick(toggle);
            compare(editor.values["app:Writer/enabled"], true);
            compare(page.profile, "");
        }
        function test_sensitive_profile_requires_confirmation() {
            editor.profiles = ["default", "app:Writer", "app:KeePass"];
            page.profile = "app:KeePass";
            const allow = findChild(page, "enableProtected");
            const confirm = findChild(page, "confirmProfileChange");
            verify(allow && confirm);
            waitForRendering(page);
            mouseClick(allow);
            tryCompare(confirm, "visible", true);
            keyClick(Qt.Key_Escape);
            tryCompare(confirm, "visible", false);
            verify(!editor.values["app:KeePass/enabled"]);
            compare(page.profile, "app:KeePass");
            mouseClick(allow);
            tryCompare(confirm, "visible", true);
            confirm.accept();
            tryCompare(confirm, "visible", false);
            compare(editor.values["app:KeePass/enabled"], true);
        }
        function test_search_is_read_only() {
            keyClick(Qt.Key_W);
            keyClick(Qt.Key_R);
            keyClick(Qt.Key_I);
            tryCompare(page, "query", "wri");
            wait(500);
            compare(editor.added, []);
            keyClick(Qt.Key_Return);
            compare(page.profile, "app:Writer");
            compare(editor.added, []);
        }
        function test_exact_open_app_keeps_its_id() {
            for (const letter of [Qt.Key_F, Qt.Key_I, Qt.Key_R, Qt.Key_E, Qt.Key_F, Qt.Key_O])
                keyClick(letter);
            keyClick(Qt.Key_Return);
            compare(editor.added, []);
            keyClick(Qt.Key_X);
            keyClick(Qt.Key_Return);
            compare(editor.added, ["firefox"]);
            compare(page.profile, "app:firefox");
        }
        function test_exclusions_are_searchable() {
            editor.profiles = ["default", "app:Writer", "app:KeePass"];
            compare(page.exclusions, ["app:KeePass"]);
            keyClick(Qt.Key_K);
            keyClick(Qt.Key_E);
            keyClick(Qt.Key_Return);
            compare(page.profile, "app:KeePass");
            compare(editor.added, []);
            editor.values = { "app:KeePass/enabled": true };
            compare(page.exclusions, []);
        }
        function test_open_application_updates() {
            compare(page.available, ["firefox"]);
            page.add("firefox");
            compare(page.profile, "app:firefox");
            compare(page.available, []);
            editor.profiles = ["default", "app:Writer"];
            editor.changed();
            compare(page.available, ["firefox"]);
            compare(page.profile, "");
        }
    }
}
