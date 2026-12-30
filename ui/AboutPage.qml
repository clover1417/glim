pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls as Controls
import QtQuick.Layouts
import org.kde.kirigami as Kirigami

Controls.Dialog {
    id: root
    anchors.centerIn: parent
    modal: true
    title: "Privacy and credits"
    standardButtons: Controls.Dialog.Close
    width: Math.min(parent.width - Kirigami.Units.gridUnit * 2, Kirigami.Units.gridUnit * 30)
    height: Math.min(parent.height - Kirigami.Units.gridUnit * 2, Kirigami.Units.gridUnit * 31)

    contentItem: PageScroll {
        Kirigami.InlineMessage {
            Layout.fillWidth: true
            type: Kirigami.MessageType.Error
            text: editor.error || editor.runtime.error || editor.runtime.warning || ""
            visible: text.length > 0
        }
        Section { text: "On your computer" }
        Controls.Label {
            Layout.fillWidth: true
            wrapMode: Text.Wrap
            text: "Glim reads the screen and translates locally first. Screenshots stay on this computer. Recent lookups are kept in memory until the reader quits."
        }
        Section {
            Layout.topMargin: Kirigami.Units.gridUnit
            text: "Online translation"
        }
        Controls.Label {
            Layout.fillWidth: true
            wrapMode: Text.Wrap
            text: "With Google Translate enabled, Glim sends English passages, uncached words, phrases and expanded terms. If you enable advance reading for an application, this can include subtitles or text under the pointer before you hold the shortcut. Turn off Use Google Translate under Lookup for local translation only."
        }
        Section {
            Layout.topMargin: Kirigami.Units.gridUnit
            text: "Language data"
        }
        Repeater {
            model: [
                ["thichhoc.com", "https://github.com/thichhoc-org/thichhoc-dict", "English to Vietnamese dictionary"],
                ["Firefox Translations", "https://github.com/mozilla/translations", "Mozilla, MPL 2.0"],
                ["NLTK English tagger", "https://github.com/nltk/nltk_data", "Matthew Honnibal, MIT"],
                ["Tesseract OCR", "https://github.com/tesseract-ocr/tessdata_fast", "Apache 2.0"],
                ["CC BY-SA 4.0", "https://creativecommons.org/licenses/by-sa/4.0/", "Dictionary and abbreviations"]
            ]
            delegate: Controls.Label {
                required property var modelData
                Layout.fillWidth: true
                Layout.bottomMargin: Kirigami.Units.largeSpacing
                text: "<a href='" + modelData[1] + "'>" + modelData[0] + "</a> · " + modelData[2]
                wrapMode: Text.Wrap
                onLinkActivated: link => Qt.openUrlExternally(link)
            }
        }
        Controls.Label {
            Layout.fillWidth: true
            textFormat: Text.PlainText
            wrapMode: Text.Wrap
            text: editor.credits
        }
    }
}
