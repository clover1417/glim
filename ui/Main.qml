pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import QtQuick.Shapes

ApplicationWindow {
    id: root
    width: 888
    height: 650
    minimumWidth: 806
    minimumHeight: 620
    visible: true
    title: "Glim"
    color: "#ffffff"
    font.family: "Noto Sans"
    font.pixelSize: 14
    readonly property color ink: "#172624"
    readonly property color sub: "#62706d"
    readonly property color edge: "#dce3e0"
    readonly property color accent: "#126652"
    readonly property bool motion: editor.values["general/motion"] !== false
    readonly property int speed: motion ? 135 : 0
    readonly property var v: editor.values
    readonly property var names: editor.profiles
    readonly property var state: editor.runtime
    property int tab: 0
    property string scope: "default"
    readonly property string prefix: scope + "/"
    property string recording: ""
    property string feedback: ""
    function caption(name) {
        if (name === "default")
            return "All applications";
        if (name === "silver")
            return "Silver Palace";
        return name.slice(4);
    }
    function edit(key, value) {
        feedback = "";
        return editor.edit(key, String(value));
    }
    function save() {
        if (editor.save()) {
            feedback = "Saved";
            savedMessage.restart();
        }
    }
    Timer {
        id: savedMessage
        interval: 1800
        onTriggered: root.feedback = ""
    }
    Shortcut {
        sequence: StandardKey.Save
        enabled: editor.dirty
        onActivated: root.save()
    }
    onClosing: event => {
        if (editor.dirty) {
            event.accepted = false;
            confirm.open();
        }
    }
    component Txt: Text {
        font.family: root.font.family
        font.pixelSize: 14
        color: root.ink
        textFormat: Text.PlainText
        verticalAlignment: Text.AlignVCenter
        renderType: Text.NativeRendering
    }
    component Hint: Txt {
        font.pixelSize: 12
        color: root.sub
    }
    component Title: Txt {
        font.pixelSize: 24
        font.weight: Font.DemiBold
        font.letterSpacing: -0.6
    }
    component LabelText: Txt {
        font.weight: Font.Medium
    }
    component Rule: Rectangle {
        Layout.fillWidth: true
        implicitHeight: 1
        color: "#e6ebe9"
    }
    component Glyph: Shape {
        id: glyph
        property string path
        property color stroke: root.sub
        implicitWidth: 20
        implicitHeight: 20
        ShapePath {
            strokeWidth: 1.55
            capStyle: ShapePath.RoundCap
            joinStyle: ShapePath.RoundJoin
            strokeColor: glyph.stroke
            fillColor: "transparent"
            PathSvg {
                path: glyph.path
            }
        }
    }
    component Btn: Button {
        id: b
        property bool primary: false
        property bool flatStyle: false
        property bool destructive: false
        implicitHeight: 38
        implicitWidth: Math.max(76, label.implicitWidth + 30)
        padding: 0
        opacity: enabled ? 1 : .43
        scale: pressed ? .973 : 1
        Behavior on scale {
            NumberAnimation {
                duration: root.motion ? 75 : 0
                easing.type: Easing.OutCubic
            }
        }
        contentItem: Txt {
            id: label
            text: b.text
            horizontalAlignment: Text.AlignHCenter
            font.weight: Font.Medium
            font.pixelSize: 13
            color: b.primary ? "white" : b.destructive ? "#a13631" : root.ink
        }
        background: Rectangle {
            radius: 8
            color: b.primary ? (b.hovered ? "#0a4e3f" : root.accent) : b.hovered ? "#eff4f2" : b.flatStyle ? "transparent" : "white"
            border.width: b.visualFocus ? 2 : b.flatStyle || b.primary ? 0 : 1
            border.color: b.visualFocus ? root.accent : root.edge
            Behavior on color {
                ColorAnimation {
                    duration: root.speed
                }
            }
        }
        HoverHandler {
            cursorShape: Qt.PointingHandCursor
        }
    }
    component Toggle: AbstractButton {
        id: sw
        required property bool value
        implicitWidth: 40
        implicitHeight: 32
        background: Rectangle {
            anchors.centerIn: parent
            width: 40
            height: 23
            radius: 12
            color: sw.value ? root.accent : "#a8b3af"
            border.width: sw.visualFocus ? 2 : 0
            border.color: "#68c4a6"
            Behavior on color {
                ColorAnimation {
                    duration: root.speed
                }
            }
            Rectangle {
                width: 17
                height: 17
                radius: 9
                y: 3
                x: sw.value ? 20 : 3
                color: "white"
                Behavior on x {
                    NumberAnimation {
                        duration: root.speed
                        easing.type: Easing.OutCubic
                    }
                }
            }
        }
        HoverHandler {
            cursorShape: Qt.PointingHandCursor
        }
    }
    component Select: ComboBox {
        id: c
        implicitHeight: 39
        implicitWidth: 190
        leftPadding: 13
        rightPadding: 32
        font: root.font
        indicator: Glyph {
            x: c.width - 28
            y: (c.height - height) / 2
            path: "M5 8 L10 13 L15 8"
        }
        contentItem: Txt {
            text: c.displayText
            elide: Text.ElideRight
            font.pixelSize: 13
        }
        background: Rectangle {
            color: c.hovered ? "#fafcfb" : "white"
            radius: 8
            border.color: c.visualFocus || c.popup.visible ? root.accent : root.edge
        }
        delegate: ItemDelegate {
            id: choice
            required property int index
            required property var modelData
            width: c.popup.availableWidth
            height: 34
            contentItem: Txt {
                text: choice.modelData
                elide: Text.ElideRight
                color: choice.index === c.currentIndex ? root.accent : root.ink
                font.pixelSize: 13
            }
            background: Rectangle {
                color: choice.hovered || choice.index === c.highlightedIndex ? "#e6f2ee" : "white"
                radius: 5
            }
        }
        popup: Popup {
            y: c.height + 4
            width: c.width
            padding: 5
            margins: 10
            implicitHeight: Math.min(248, options.contentHeight + 10)
            contentItem: ListView {
                id: options
                clip: true
                model: c.delegateModel
                currentIndex: c.highlightedIndex
                ScrollIndicator.vertical: ScrollIndicator {}
            }
            background: Rectangle {
                color: "white"
                border.color: root.edge
                radius: 9
            }
            enter: Transition {
                NumberAnimation {
                    property: "opacity"
                    from: .3
                    to: 1
                    duration: root.motion ? 85 : 0
                }
            }
        }
        HoverHandler {
            cursorShape: Qt.PointingHandCursor
        }
    }
    component Count: RowLayout {
        id: num
        Layout.fillWidth: false
        required property string field
        required property int low
        required property int high
        property int step: 1
        property string unit: " px"
        readonly property int current: root.v[field] ?? 0
        spacing: 4
        Btn {
            text: "−"
            implicitWidth: 34
            implicitHeight: 35
            enabled: num.current > num.low
            onClicked: root.edit(num.field, Math.max(num.low, num.current - num.step))
        }
        Txt {
            text: num.current + num.unit
            horizontalAlignment: Text.AlignHCenter
            Layout.preferredWidth: num.unit === " ms" ? 76 : 60
            font.pixelSize: 13
        }
        Btn {
            text: "+"
            implicitWidth: 34
            implicitHeight: 35
            enabled: num.current < num.high
            onClicked: root.edit(num.field, Math.min(num.high, num.current + num.step))
        }
    }
    component Pair: ColumnLayout {
        property alias label: heading.text
        property alias note: description.text
        spacing: 3
        Layout.fillWidth: true
        LabelText {
            id: heading
            Layout.fillWidth: true
        }
        Hint {
            id: description
            Layout.fillWidth: true
            wrapMode: Text.WordWrap
            visible: text.length > 0
        }
    }
    component Setting: RowLayout {
        id: row
        property alias label: words.label
        property alias note: words.note

        spacing: 16
        Layout.fillWidth: true
        Pair {
            id: words
        }
    }
    component Sheet: Popup {
        anchors.centerIn: Overlay.overlay
        width: 420
        modal: true
        focus: true
        padding: 24
        background: Rectangle {
            color: "white"
            radius: 15
            border.color: root.edge
        }
        Overlay.modal: Rectangle {
            color: "#47132220"
        }
        enter: Transition {
            NumberAnimation {
                property: "opacity"
                from: 0
                to: 1
                duration: root.speed
            }
        }
    }
    component View: Item {
        required property int number
        visible: opacity > 0
        enabled: root.tab === number
        opacity: root.tab === number ? 1 : 0
        x: root.tab === number ? 0 : (root.tab > number ? -12 : 12)
        width: parent.width
        height: parent.height
        Behavior on opacity {
            NumberAnimation {
                duration: root.speed
                easing.type: Easing.OutCubic
            }
        }
        Behavior on x {
            NumberAnimation {
                duration: root.speed
                easing.type: Easing.OutCubic
            }
        }
    }

    Rectangle {
        id: rail
        anchors {
            left: parent.left
            top: parent.top
            bottom: parent.bottom
        }
        width: 194
        color: "#f3f6f5"
        Rectangle {
            anchors.right: parent.right
            height: parent.height
            width: 1
            color: "#e7ece9"
        }
        Row {
            x: 23
            y: 27
            spacing: 11
            Image {
                source: "qrc:/assets/glim.svg"
                width: 34
                height: 34
                sourceSize: Qt.size(68, 68)
            }
            Txt {
                text: "Glim"
                font.pixelSize: 22
                font.weight: Font.DemiBold
                font.letterSpacing: -.6
                height: 34
            }
        }
        Column {
            width: parent.width - 28
            x: 14
            y: 103
            spacing: 6
            z: 1
            Rectangle {
                parent: rail
                width: rail.width - 28
                x: 14
                y: 103 + root.tab * 50
                height: 44
                radius: 9
                color: "#dcece6"
                Behavior on y {
                    NumberAnimation {
                        duration: root.motion ? 185 : 0
                        easing.type: Easing.OutCubic
                    }
                }
            }
            Repeater {
                model: [["Reading card", "M4 3 H16 Q18 3 18 5 V15 Q18 17 16 17 H4 Q2 17 2 15 V5 Q2 3 4 3 M6 7 H14 M6 11 H11"], ["Shortcuts", "M3 4 H17 Q19 4 19 6 V14 Q19 16 17 16 H3 Q1 16 1 14 V6 Q1 4 3 4 M5 8 h.2 M10 8 h.2 M15 8 h.2 M6 12 H14"], ["Advanced", "M2 5 H5 M9 5 H18 M2 15 H11 M15 15 H18 M5 5 a2 2 0 1 0 4 0 a2 2 0 1 0 -4 0 M11 15 a2 2 0 1 0 4 0 a2 2 0 1 0 -4 0"]]
                delegate: AbstractButton {
                    id: nav
                    required property int index
                    required property var modelData
                    width: rail.width - 28
                    height: 44
                    readonly property bool chosen: root.tab === index
                    onClicked: root.tab = index
                    background: Rectangle {
                        radius: 9
                        color: nav.hovered && !nav.chosen ? "#e9efed" : "transparent"
                        border.width: nav.visualFocus ? 1 : 0
                        border.color: root.accent
                    }
                    contentItem: Row {
                        leftPadding: 13
                        spacing: 11
                        Glyph {
                            path: nav.modelData[1]
                            stroke: nav.chosen ? root.accent : root.sub
                            anchors.verticalCenter: parent.verticalCenter
                        }
                        Txt {
                            text: nav.modelData[0]
                            color: nav.chosen ? root.accent : root.ink
                            font.weight: nav.chosen ? Font.DemiBold : Font.Normal
                            anchors.verticalCenter: parent.verticalCenter
                            font.pixelSize: 13
                        }
                    }
                    HoverHandler {
                        cursorShape: Qt.PointingHandCursor
                    }
                }
            }
        }
        ColumnLayout {
            x: 22
            width: rail.width - 44
            spacing: 10
            anchors.bottom: parent.bottom
            anchors.bottomMargin: 25
            RowLayout {
                Layout.fillWidth: true
                LabelText {
                    text: root.state.enabled ? "Lookup on" : "Paused"
                    font.pixelSize: 13
                    Layout.fillWidth: true
                }
                Toggle {
                    value: !!root.state.enabled
                    onClicked: editor.toggle()
                    Accessible.name: "Enable lookup"
                }
            }
            Hint {
                text: "English  →  Vietnamese"
                font.pixelSize: 12
            }
        }
    }
    Item {
        anchors {
            left: rail.right
            right: parent.right
            top: parent.top
            bottom: footer.top
            leftMargin: 35
            rightMargin: 35
            topMargin: 26
            bottomMargin: 14
        }
        clip: true
        View {
            number: 0
            ColumnLayout {
                anchors.fill: parent
                spacing: 14
                Title {
                    text: "Reading card"
                }
                Rectangle {
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    Layout.minimumHeight: 136
                    Layout.maximumHeight: 224
                    color: "#eaf1ee"
                    radius: 12
                    clip: true
                    Image {
                        id: preview
                        anchors.centerIn: parent
                        source: "image://glim/" + editor.revision
                        cache: false
                        smooth: true
                        width: Math.min(implicitWidth / 2, parent.width - 60)
                        height: Math.min(implicitHeight / 2, parent.height - 22)
                        fillMode: Image.PreserveAspectFit
                    }
                    Hint {
                        x: 15
                        y: 12
                        text: "Preview"
                        font.weight: Font.Medium
                        color: "#556b62"
                    }
                }
                RowLayout {
                    Layout.fillWidth: true
                    spacing: 20
                    ColumnLayout {
                        Layout.fillWidth: true
                        spacing: 6
                        LabelText {
                            text: "Typeface"
                        }
                        Select {
                            Layout.fillWidth: true
                            model: editor.fonts
                            currentIndex: editor.fonts.indexOf(root.v["widget/font"])
                            onActivated: root.edit("widget/font", currentText)
                        }
                    }
                    ColumnLayout {
                        spacing: 6
                        LabelText {
                            text: "Text size"
                        }
                        Count {
                            field: "widget/size"
                            low: 12
                            high: 26
                        }
                    }
                    ColumnLayout {
                        spacing: 6
                        LabelText {
                            text: "Placement"
                        }
                        Select {
                            implicitWidth: 126
                            model: ["Automatic", "Above", "Below"]
                            currentIndex: ["auto", "above", "below"].indexOf(root.v["widget/position"])
                            onActivated: root.edit("widget/position", ["auto", "above", "below"][currentIndex])
                        }
                    }
                }
                RowLayout {
                    spacing: 16
                    LabelText {
                        text: "Scale"
                    }
                    Slider {
                        id: scaleControl
                        Layout.fillWidth: true
                        from: 75
                        to: 200
                        stepSize: 5
                        implicitHeight: 32
                        value: Math.round(root.v["widget/scale"] * 100)
                        onMoved: root.edit("widget/scale", value / 100)
                        background: Rectangle {
                            x: scaleControl.leftPadding
                            width: scaleControl.availableWidth
                            height: 4
                            radius: 2
                            y: (scaleControl.height - height) / 2
                            color: root.edge
                            Rectangle {
                                width: scaleControl.visualPosition * parent.width
                                height: 4
                                radius: 2
                                color: root.accent
                            }
                        }
                        handle: Rectangle {
                            x: scaleControl.leftPadding + scaleControl.visualPosition * (scaleControl.availableWidth - width)
                            y: (scaleControl.height - height) / 2
                            width: 17
                            height: 17
                            radius: 9
                            color: "white"
                            border.color: root.accent
                            border.width: 3
                            scale: scaleControl.pressed ? 1.16 : 1
                            Behavior on scale {
                                NumberAnimation {
                                    duration: root.speed
                                }
                            }
                        }
                    }
                    Txt {
                        text: Math.round(scaleControl.value) + "%"
                        Layout.preferredWidth: 44
                        font.pixelSize: 13
                    }
                    LabelText {
                        text: "Width"
                    }
                    Count {
                        field: "widget/width"
                        low: 260
                        high: 640
                        step: 10
                    }
                }
                Rule {}
                LabelText {
                    text: "Card colors"
                }
                RowLayout {
                    Layout.fillWidth: true
                    spacing: 10
                    Repeater {
                        model: [["Background", "background"], ["Meaning", "accent"], ["Text", "foreground"], ["Phrase", "muted"]]
                        delegate: Btn {
                            id: swatch
                            required property var modelData
                            Layout.fillWidth: true
                            Layout.preferredWidth: 120
                            contentItem: Row {
                                leftPadding: 11
                                spacing: 8
                                Rectangle {
                                    width: 19
                                    height: 19
                                    radius: 6
                                    anchors.verticalCenter: parent.verticalCenter
                                    color: root.v["widget/" + swatch.modelData[1]] || "white"
                                    border.color: "#21000000"
                                }
                                Txt {
                                    text: swatch.modelData[0]
                                    anchors.verticalCenter: parent.verticalCenter
                                    font.pixelSize: 12
                                }
                            }
                            onClicked: editor.color(modelData[1])
                        }
                    }
                }
                Item {
                    Layout.maximumHeight: 8
                    Layout.fillHeight: true
                }
            }
        }
        View {
            number: 1
            ColumnLayout {
                anchors.fill: parent
                spacing: 14
                Title {
                    text: "Shortcuts"
                }
                Hint {
                    text: "Use a default shortcut everywhere, or choose different keys for a specific app."
                }
                RowLayout {
                    Layout.fillWidth: true
                    spacing: 12
                    Select {
                        Layout.fillWidth: true
                        model: root.names.map(id => root.caption(id))
                        currentIndex: root.names.indexOf(root.scope)
                        onActivated: root.scope = root.names[currentIndex]
                    }
                    Btn {
                        text: "Add application"
                        onClicked: {
                            editor.listApps();
                            appId.clear();
                            choose.open();
                        }
                    }
                }
                Setting {
                    label: root.scope === "default" ? "Enable lookup by default" : "Enable lookup here"
                    note: root.scope === "default" ? "Individual profiles take priority." : "Turn this off to exclude the application."
                    Toggle {
                        value: !!root.v[root.prefix + "enabled"]
                        onClicked: root.edit(root.prefix + "enabled", !value)
                    }
                }
                Rule {}
                Setting {
                    label: "Hold to look up"
                    note: "Keep these keys down while pointing at text."
                    Btn {
                        text: (root.v[root.prefix + "hold"] || "").replace(/\+/g, " + ")
                        implicitWidth: 180
                        onClicked: root.record("hold")
                    }
                }
                Setting {
                    label: "Show details"
                    note: "Press this extra key during lookup."
                    Btn {
                        text: root.v[root.prefix + "expand"] || ""
                        implicitWidth: 180
                        onClicked: root.record("expand")
                    }
                }
                Setting {
                    label: "Copy screenshot"
                    note: "Copy this screen with the card while holding the lookup keys."
                    Btn {
                        text: root.v[root.prefix + "screenshot"] || ""
                        implicitWidth: 180
                        onClicked: root.record("screenshot")
                    }
                }
                Setting {
                    label: "Right-click for details"
                    note: "X11 and XWayland only. Games can also receive the click."
                    Toggle {
                        value: !!root.v[root.prefix + "right_click"]
                        onClicked: root.edit(root.prefix + "right_click", !value)
                    }
                }
                Rule {}
                Setting {
                    label: "Text recognition"
                    note: "Automatic tries the other reading mode if the first misses."
                    Select {
                        implicitWidth: 180
                        model: ["Automatic", "Game subtitles", "Document text"]
                        currentIndex: ["auto", "game", "document"].indexOf(root.v[root.prefix + "mode"])
                        onActivated: root.edit(root.prefix + "mode", ["auto", "game", "document"][currentIndex])
                    }
                }
                Item {
                    Layout.fillHeight: true
                }
                Btn {
                    visible: root.scope.startsWith("app:")
                    text: "Remove override"
                    destructive: true
                    flatStyle: true
                    onClicked: {
                        const old = root.scope;
                        root.scope = "default";
                        editor.remove(old);
                    }
                }
            }
        }
        View {
            number: 2
            ColumnLayout {
                anchors.fill: parent
                spacing: 13
                Title {
                    text: "Advanced"
                }
                Setting {
                    label: "Native Wayland support"
                    note: "Use KWin on KDE Plasma. X11 windows use direct capture."
                    Toggle {
                        value: !!root.v["general/wayland"]
                        onClicked: root.edit("general/wayland", !value)
                    }
                }
                Setting {
                    label: "Settings animations"
                    note: "The in-game card always appears immediately."
                    Toggle {
                        value: !!root.v["general/motion"]
                        onClicked: root.edit("general/motion", !value)
                    }
                }
                Setting {
                    label: "Distance from pointer"
                    Count {
                        field: "widget/margin"
                        low: 8
                        high: 80
                        step: 2
                    }
                }
                Rule {}
                Setting {
                    label: "Prepare Silver Palace dialogue"
                    note: "Read subtitles and hovered log entries before you press the shortcut."
                    Toggle {
                        value: !!root.v["silver/prefetch"]
                        onClicked: root.edit("silver/prefetch", !value)
                    }
                }
                Setting {
                    label: "Scan interval"
                    enabled: !!root.v["silver/prefetch"]
                    opacity: enabled ? 1 : .5
                    Count {
                        field: "silver/interval_ms"
                        low: 200
                        high: 3000
                        step: 20
                        unit: " ms"
                    }
                }
                Rule {}
                Hint {
                    Layout.fillWidth: true
                    wrapMode: Text.WordWrap
                    text: "OCR runs locally. Glim sends recognized English text to Google Translate. Other applications are read only while you hold the shortcut."
                }
                Hint {
                    Layout.fillWidth: true
                    wrapMode: Text.WordWrap
                    text: root.state.screenshot_error || root.state.warning || ((root.state.wayland ? "KWin connected" : "X11 only") + "    ·    " + (root.state.blocks || 0) + " cached blocks    ·    " + (root.state.dictionary ? "Dictionary ready" : "Dictionary offline"))
                }
                Item {
                    Layout.fillHeight: true
                }
                RowLayout {
                    Btn {
                        text: "Open glim.conf"
                        onClicked: editor.openConfig()
                    }
                    Btn {
                        text: "Credits"
                        flatStyle: true
                        onClicked: credits.open()
                    }
                }
            }
        }
    }
    Rectangle {
        id: footer
        anchors {
            left: rail.right
            right: parent.right
            bottom: parent.bottom
        }
        height: 75
        color: "white"
        Rectangle {
            anchors.top: parent.top
            width: parent.width
            height: 1
            color: "#e6ebe9"
        }
        RowLayout {
            anchors.fill: parent
            anchors.leftMargin: 35
            anchors.rightMargin: 35
            spacing: 10
            Hint {
                Layout.fillWidth: true
                wrapMode: Text.WordWrap
                color: editor.error ? "#a43834" : root.sub
                text: editor.error || root.feedback || (editor.dirty ? "Unsaved changes" : "")
            }
            Btn {
                text: "Revert"
                visible: editor.dirty || !!editor.error
                flatStyle: true
                onClicked: {
                    root.scope = "default";
                    editor.reset();
                }
            }
            Btn {
                text: "Apply changes"
                enabled: editor.dirty
                primary: true
                onClicked: root.save()
            }
        }
    }
    function record(key) {
        recording = key;
        capture.combo = "";
        capture.error = "";
        capture.open();
        keyArea.forceActiveFocus();
    }
    Sheet {
        id: capture
        property string combo: ""
        property string error: ""
        function accept(value) {
            if (root.edit(root.prefix + root.recording, value))
                close();
            else
                error = "Choose different keys for lookup, details and screenshots.";
        }
        contentItem: ColumnLayout {
            id: keyArea
            spacing: 14
            focus: true
            Keys.onPressed: event => {
                event.accepted = true;
                if (event.isAutoRepeat)
                    return;
                capture.error = "";
                if (event.key === Qt.Key_Escape) {
                    capture.close();
                    return;
                }
                const parts = [];
                if ((event.modifiers & Qt.ControlModifier) || event.key === Qt.Key_Control)
                    parts.push("Ctrl");
                if ((event.modifiers & Qt.AltModifier) || event.key === Qt.Key_Alt)
                    parts.push("Alt");
                if ((event.modifiers & Qt.ShiftModifier) || event.key === Qt.Key_Shift)
                    parts.push("Shift");
                if ((event.modifiers & Qt.MetaModifier) || event.key === Qt.Key_Meta)
                    parts.push("Meta");
                let key = "";
                if ((event.key >= Qt.Key_A && event.key <= Qt.Key_Z) || (event.key >= Qt.Key_0 && event.key <= Qt.Key_9))
                    key = String.fromCharCode(event.key);
                else if (event.key >= Qt.Key_F1 && event.key <= Qt.Key_F12)
                    key = "F" + (event.key - Qt.Key_F1 + 1);
                else if (event.key === Qt.Key_Space)
                    key = "Space";
                if (root.recording !== "hold") {
                    if (key)
                        capture.accept(key);
                    return;
                }
                if (key)
                    parts.push(key);
                capture.combo = parts.join("+");
                if (key)
                    capture.accept(capture.combo);
            }
            Keys.onReleased: event => {
                if (!event.isAutoRepeat && root.recording === "hold" && capture.combo && capture.visible && [Qt.Key_Control, Qt.Key_Alt, Qt.Key_Shift, Qt.Key_Meta].includes(event.key)) {
                    const next = capture.combo;
                    capture.combo = "";
                    if (!capture.error)
                        capture.accept(next);
                }
            }
            Title {
                text: root.recording === "hold" ? "Press a shortcut" : root.recording === "screenshot" ? "Press a screenshot key" : "Press a detail key"
                font.pixelSize: 20
            }
            Txt {
                Layout.fillWidth: true
                wrapMode: Text.WordWrap
                text: root.recording === "hold" ? "Use a modifier with a letter, number, Space or F1 to F12. You can also hold Alt or a pair of modifiers." : "Use one letter, number, Space or F1 to F12."
            }
            LabelText {
                color: root.accent
                text: capture.combo.replace(/\+/g, " + ") || "Waiting for keys"
            }
            Hint {
                visible: !!capture.error
                color: "#a43834"
                text: capture.error
            }
            Btn {
                text: "Cancel"
                onClicked: capture.close()
                Layout.alignment: Qt.AlignRight
            }
        }
    }
    Sheet {
        id: choose
        contentItem: ColumnLayout {
            spacing: 15
            Title {
                text: "Add application"
                font.pixelSize: 20
            }
            Hint {
                text: "Select a running app or enter its application ID."
            }
            TextField {
                id: appId
                Layout.fillWidth: true
                implicitHeight: 40
                leftPadding: 12
                placeholderText: "Application ID"
                selectByMouse: true
                background: Rectangle {
                    radius: 7
                    border.color: appId.activeFocus ? root.accent : root.edge
                }
            }
            ListView {
                id: running
                Layout.fillWidth: true
                Layout.preferredHeight: 170
                clip: true
                model: editor.apps.filter(name => !root.names.includes("app:" + name))
                delegate: ItemDelegate {
                    id: entry
                    required property string modelData
                    width: running.width
                    height: 34
                    contentItem: Txt {
                        text: entry.modelData
                        elide: Text.ElideRight
                        font.pixelSize: 13
                    }
                    background: Rectangle {
                        color: entry.hovered || entry.modelData === appId.text ? "#e5f2ed" : "white"
                        radius: 6
                    }
                    onClicked: appId.text = modelData
                }
                ScrollIndicator.vertical: ScrollIndicator {}
            }
            Hint {
                visible: !!editor.error
                text: editor.error
                color: "#a43834"
            }
            RowLayout {
                Layout.alignment: Qt.AlignRight
                Btn {
                    text: "Cancel"
                    flatStyle: true
                    onClicked: choose.close()
                }
                Btn {
                    text: "Add"
                    primary: true
                    enabled: appId.text.trim().length > 0
                    onClicked: {
                        const key = appId.text.trim();
                        if (editor.add(key)) {
                            root.scope = "app:" + key;
                            choose.close();
                        }
                    }
                }
            }
        }
    }
    Sheet {
        id: credits
        width: 490
        contentItem: ColumnLayout {
            spacing: 15
            Title {
                text: "Dictionary credits"
                font.pixelSize: 20
            }
            Txt {
                Layout.fillWidth: true
                wrapMode: Text.WordWrap
                text: "Dữ liệu từ điển: Từ điển Anh-Việt thichhoc.com (thichhoc-dict), giấy phép CC BY-SA 4.0.\nNguồn gốc: WordNet 3.1 (Princeton), CMUdict (CMU), Wiktionary.\nĐã chỉnh sửa dữ liệu: chọn trường và lập chỉ mục tra cứu."
            }
            Hint {
                text: "https://github.com/thichhoc-org/thichhoc-dict\nhttps://creativecommons.org/licenses/by-sa/4.0/"
            }
            Hint {
                Layout.fillWidth: true
                wrapMode: Text.WordWrap
                text: "English tagging: Matthew Honnibal, NLTK English perceptron model (MIT).\nOCR: Tesseract. Translation: Google Translate."
            }
            Btn {
                text: "Close"
                Layout.alignment: Qt.AlignRight
                onClicked: credits.close()
            }
        }
    }
    Sheet {
        id: confirm
        width: 450
        contentItem: ColumnLayout {
            spacing: 20
            Title {
                text: "Save changes before closing?"
                font.pixelSize: 19
            }
            RowLayout {
                Layout.alignment: Qt.AlignRight
                Btn {
                    text: "Cancel"
                    flatStyle: true
                    onClicked: confirm.close()
                }
                Btn {
                    text: "Discard"
                    destructive: true
                    onClicked: Qt.quit()
                }
                Btn {
                    text: "Save"
                    primary: true
                    onClicked: {
                        if (editor.save())
                            Qt.quit();
                        else
                            confirm.close();
                    }
                }
            }
        }
    }
}
