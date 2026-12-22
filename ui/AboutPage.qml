import QtQuick.Layouts
import org.kde.kirigami as Kirigami
import org.kde.kirigamiaddons.formcard as FormCard

FormCard.FormCardPage {
    title: "Privacy and Credits"

    FormCard.FormCard {
        Layout.topMargin: Kirigami.Units.gridUnit

        FormCard.FormTextDelegate {
            text: "Screen reading"
            description: "Runs on this computer. Screenshots are never uploaded."
        }
        FormCard.FormDelegateSeparator {}
        FormCard.FormTextDelegate {
            text: "Translation"
            description: "The English text around the pointer is sent to Google Translate."
        }
    }

    FormCard.FormHeader {
        title: "Data"
    }
    FormCard.FormCard {
        Layout.bottomMargin: Kirigami.Units.gridUnit

        FormCard.FormLinkDelegate {
            text: "Từ điển Anh-Việt thichhoc.com"
            description: "CC BY-SA 4.0. Nguồn gốc: WordNet 3.1, CMUdict, Wiktionary. Glim chọn trường dữ liệu và lập chỉ mục tra cứu."
            url: "https://github.com/thichhoc-org/thichhoc-dict"
        }
        FormCard.FormDelegateSeparator {}
        FormCard.FormLinkDelegate {
            text: "NLTK English perceptron tagger"
            description: "Matthew Honnibal, MIT"
            url: "https://github.com/nltk/nltk_data"
        }
        FormCard.FormDelegateSeparator {}
        FormCard.FormLinkDelegate {
            text: "Tesseract OCR"
            description: "Apache 2.0"
            url: "https://github.com/tesseract-ocr/tessdata_fast"
        }
    }
}
