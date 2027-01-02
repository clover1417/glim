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
        property var fields: [
            { key: "meaning", label: "Meaning in context", compact: true, details: true },
            { key: "translation", label: "Full translation", compact: false, details: true },
            { key: "source", label: "Original passage", compact: false, details: true }
        ]
        property QtObject updates: QtObject {
            property string version: "1.0.0"
            property string available
            property string status
            property bool automatic: false
            property bool reminder: false
            property bool checking: false
            property int opened: 0
            function check() { checking = true; }
            function update() { opened++; }
            function dismiss() { reminder = false; }
            function setAutomatic(on) { automatic = on; }
        }
        property int revision: 0
        property bool editable: true
        property bool switching: false
        property bool example: true
        property string error
        property string credits
        property var runtime: ({ enabled: true })
        property var samples: []
        function description() { return ""; }
        property bool wayland: false
        property bool startup: false
        property string startupError
        function setStartup(enabled) { startup = enabled; }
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
            values = Object.assign({}, values, { [key]: key.startsWith("widget/") ? value : value === "true" });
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
    Component {
        id: shell
        Main {}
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
            const automatic = findChild(form, "updateReminders");
            compare(automatic.visible, data.profile === "default");
            if (automatic.visible) {
                automatic.forceActiveFocus();
                keyClick(Qt.Key_Space);
                compare(editor.updates.automatic, true);
                keyClick(Qt.Key_Space);
                compare(editor.updates.automatic, false);
                findChild(form, "checkUpdates").forceActiveFocus();
                keyClick(Qt.Key_Space);
                compare(editor.updates.checking, true);
                editor.updates.checking = false;
                const update = findChild(form, "downloadUpdate");
                verify(!update.visible);
                editor.updates.available = "1.1.0";
                verify(update.visible);
                update.forceActiveFocus();
                keyClick(Qt.Key_Space);
                compare(editor.updates.opened, 1);
                editor.updates.available = "";
            }
            const login = findChild(form, "startAtLogin");
            verify(login);
            compare(login.visible, data.profile === "default");
            if (login.visible) {
                editor.editable = false;
                verify(login.enabled);
                login.forceActiveFocus();
                keyClick(Qt.Key_Space);
                compare(editor.startup, true);
                keyClick(Qt.Key_Space);
                compare(editor.startup, false);
                editor.editable = true;
            }
            const controls = fields(form);
            tryVerify(() => {
                let right = -1;
                let bottom = 0;
                for (const key of ["hold", "expand", "screenshot", "delay_ms", "mode"]) {
                    const field = controls[data.profile + "/" + key];
                    const rect = field.mapToItem(form, 0, 0, field.width, field.height);
                    if (rect.x < form.width / 3 || rect.y < bottom || rect.x + rect.width > form.width)
                        return false;
                    if (right >= 0 && Math.abs(right - rect.x - rect.width) > 1)
                        return false;
                    right = rect.x + rect.width;
                    bottom = rect.y + rect.height;
                }
                return true;
            }, 1000, "Shortcut, delay and recognition fields align in a separate column");
        }
        function fields(form) {
            const controls = {};
            function collect(item) {
                if (item.setting)
                    controls[item.setting] = item;
                else
                    for (const child of item.children)
                        collect(child);
            }
            collect(form);
            return controls;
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
            const controls = fields(form);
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
                    && bounds["widget/size"].y >= font.y + font.height;
            }, 1000, "Text size and pointer distance have separate, visible rows");
        }
        function test_customize() {
            editor.values = {
                "widget/font": "Noto Sans", "widget/position": "auto",
                "widget/accent": "blue", "widget/foreground": "black",
                "widget/muted": "gray", "widget/background": "white",
                "widget/compact": "meaning", "widget/details": "meaning,translation,source"
            };
            const form = createTemporaryObject(appearance, page.parent, {
                width: Desktop.unit * 20, height: page.height
            });
            function press(name) {
                const button = findChild(form, name);
                verify(button && button.visible && button.enabled, name);
                button.forceActiveFocus();
                keyClick(Qt.Key_Space);
                wait(0);
            }
            press("editQuick");
            verify(!findChild(form, "hide-meaning").enabled);
            press("add-translation");
            press("up-translation");
            compare(editor.values["widget/compact"], "translation,meaning");
            press("hide-meaning");
            compare(editor.values["widget/compact"], "translation");
            compare(editor.values["widget/details"], "meaning,translation,source");
            press("finishLayout");
            press("editDetails");
            verify(form.editingDetails);
            press("down-meaning");
            compare(editor.values["widget/details"], "translation,meaning,source");
            keyClick(Qt.Key_Space);
            tryVerify(() => editor.values["widget/details"] === "translation,source,meaning");
            wait(0);
            const caption = findChild(findChild(form, "field-source"), "caption");
            mouseClick(caption);
            compare(editor.values["widget/details"], "translation,source,meaning");
            press("resetLayout");
            compare(editor.values["widget/details"], "meaning,translation,source");
            compare(editor.values["widget/compact"], "translation");
        }
        function test_window_reflow() {
            editor.values = {
                "default/hold": "Alt", "default/expand": "F6", "default/mode": "auto", "widget/scale": 1, "widget/margin": 18,
                "widget/compact": "meaning", "widget/details": "meaning,translation,source",
                "widget/font": "Noto Sans", "widget/position": "auto", "widget/accent": "blue",
                "widget/foreground": "black", "widget/muted": "gray", "widget/background": "white"
            };
            const window = createTemporaryObject(shell, null);
            verify(window);
            const preview = findChild(window.contentItem, "previewPane");
            const pages = findChild(window.contentItem, "pages");
            verify(preview && pages);
            window.width = Desktop.unit * 68;
            window.height = Desktop.unit * 35;
            tryVerify(() => preview.visible && pages.width > 0 && preview.width > 0 && preview.height > 0
                && (Desktop.mac ? pages.y >= preview.height : preview.x >= pages.width));
            for (const i of [1, 2, 0]) {
                window.openPage(i);
                tryCompare(pages, "currentIndex", i);
                tryVerify(() => preview.visible && preview.height > 0);
            }
            const apps = findChild(pages, "applications");
            window.openPage(2);
            apps.profile = "app:Writer";
            window.openPage(0);
            editor.profiles = ["default"];
            editor.changed();
            compare(apps.profile, "");
            verify(!window.activeFocusItem || window.activeFocusItem.visible);
            const online = findChild(pages, "general/online");
            window.requestActivate();
            online.forceActiveFocus(Qt.TabFocusReason);
            tryCompare(online, "activeFocus", true);
            window.openPage(1);
            keyClick(Qt.Key_Space);
            verify(!editor.values["general/online"], "A hidden privacy switch must not take keyboard input");
            window.openPage(0);
            online.forceActiveFocus(Qt.TabFocusReason);
            window.width = window.minimumWidth;
            window.height = Desktop.unit * 24;
            tryVerify(() => !window.sidebar && preview.width === window.width
                && pages.y >= preview.height && pages.height > 0);
            compare(pages.currentIndex, 0);
            tryVerify(() => {
                const y = online.mapToItem(pages, 0, 0).y;
                return online.activeFocus && y >= 0 && y + online.height <= pages.height;
            }, 1000, "The focused control must stay in view after resizing");
            const messages = findChild(window.contentItem, "notices");
            editor.error = "A configuration error. ".repeat(40);
            tryVerify(() => messages.height > 0 && messages.contentHeight > messages.height);
            verify(preview.height > 0 && pages.height > 0);
            editor.updates.available = "1.0.1";
            editor.updates.reminder = true;
            const update = findChild(window.contentItem, "updateNow");
            update.forceActiveFocus();
            tryVerify(() => {
                const y = update.mapToItem(window.contentItem, 0, 0).y;
                return update.activeFocus && y >= messages.y + messages.height &&
                    y + update.height <= preview.mapToItem(window.contentItem, 0, 0).y;
            }, 500, "The reminder stays visible even with a long warning");
            editor.updates.reminder = false;
            editor.updates.available = "";
            editor.error = "";
            if (Desktop.linux) {
                compare(window.color, Desktop.surface(window));
                compare(preview.color, window.color);
            }
            window.openPage(1);
            const cardView = findChild(window.contentItem, "cardPreview");
            for (const details of [false, true]) {
                const edit = findChild(window.contentItem, details ? "editDetails" : "editQuick");
                edit.clicked();
                compare(cardView.expanded, details);
                cardView.toggleView();
                compare(cardView.expanded, details);
                cardView.toggleView();
                findChild(window.contentItem, "finishLayout").clicked();
            }
            window.close();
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
