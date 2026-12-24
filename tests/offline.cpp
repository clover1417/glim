#include "offline.h"
#include "acronyms.h"
#include "explanation.h"
#include "phrases.h"
#include <QCoreApplication>
#include <QFile>
#include <QTextStream>
#include <memory>

using namespace glim;
namespace {
int failures = 0;
void check(bool pass, const QString& what) {
    if (pass)
        return;
    ++failures;
    QTextStream(stderr) << "FAIL: " << what << Qt::endl;
}
Block line(const QString& text) {
    Block b;
    for (const auto& word : text.split(' '))
        b.append(word, QRect(10 + b.text.size() * 10, 10, word.size() * 10, 18));
    return b;
}
QByteArray file(const QString& name) {
    QFile source(QCoreApplication::applicationDirPath() + "/en-vi/" + name);
    return source.open(QIODevice::ReadOnly) ? source.readAll() : QByteArray{};
}
std::string_view view(const QByteArray& bytes) {
    return {bytes.constData(), size_t(bytes.size())};
}
// The sense of the first word with these letters.
Acronym sense(const QString& text, const QString& spelling) {
    const auto block = line(text);
    const auto found = acronyms(block);
    for (int i = 0; i < block.words.size(); ++i)
        if (found.contains(i) && found[i].spelling == spelling)
            return found[i];
    return {};
}
// The entry for a word, as the card of a sentence that was translated on this computer has it.
Definition explained(const QString& text, const QString& word) {
    const auto block = line(text);
    for (const auto& gloss : interpret(block, Offline::shared().translate(block), {}).glosses)
        if (wordKey(gloss.word) == word)
            return explain(gloss);
    return {};
}
} // namespace
int main(int argc, char** argv) {
    QCoreApplication app(argc, argv);
    const auto& offline = Offline::shared();
    if (!offline.available() || !taggerReady()) {
        QTextStream(stderr) << "FAIL: the translation model is missing" << Qt::endl;
        return 1;
    }

    const QStringList sentences{"The build failed because the lock file was out of date.",
                                "She turned the key twice, but the old door would not open.",
                                "Each thread has its own connection, so that is safe.", "Settings",
                                "42"};
    const auto model = file("model.bin"), shortlist = file("shortlist.bin"),
               vocabulary = file("vocab.spm");
    const Pieces pieces(view(vocabulary));
    Network network(view(model), view(shortlist));
    for (const auto& sentence : sentences) {
        auto ids = pieces.encode(sentence.split(' ')).ids;
        ids.push_back(0);
        network.use(Network::Kernel::Plain);
        const auto plain = network.translate(ids);
        network.use(Network::best());
        const auto fast = network.translate(ids);
        check(!plain.ids.empty() && plain.ids == fast.ids && plain.source == fast.source,
              "every processor gives the same translation: " + sentence);
    }

    const auto thread = line("Each thread has its own dictionary connection, so that is safe.");
    const auto rendering = offline.translate(thread);
    check(rendering.words.size() == rendering.source.size() && rendering.words.size() > 6,
          "every translated word knows where it came from");
    for (int i = 0; i < thread.words.size(); ++i)
        if (thread.words[i].text == "dictionary") {
            QStringList mine;
            for (int k = 0; k < rendering.words.size(); ++k)
                if (rendering.source[k] == i)
                    mine << rendering.words[k];
            check(mine.join(' ').contains("từ điển"),
                  "a word finds its translation: " + mine.join(' '));
        }
    check(offline.translate(Block{}).words.isEmpty(), "an empty text has no translation");

    const struct {
        const char *text, *spelling, *full;
    } known[] = {
        {"The installed reader uses 177 MB of memory.", "MB", "megabyte"},
        {"The download is 3GB large.", "GB", "gigabyte"},
        {"The API returns an error when the token has expired.", "API",
         "application programming interface"},
        {"The TLS handshake failed because the certificate has expired.", "TLS",
         "Transport Layer Security"},
        {"The patient has a high risk of TLS after chemotherapy for the tumor.", "TLS",
         "tumor lysis syndrome"},
        {"Please send me the signed contract ASAP.", "ASAP", "as soon as possible"},
        {"The CEO announced that the company will cut five hundred jobs.", "CEO",
         "chief executive officer"},
        {"does the api need a key", "api", "application programming interface"},
        {"The HR department asked the CEO to answer.", "HR", "human resources"},
        {"She finished her PhD at a small university.", "PhD", "Doctor of Philosophy"},
        {"A DDoS attack took the website down for hours.", "DDoS", "Distributed Denial of Service"},
        {"We talk on an IRC channel with other developers.", "IRC", "Internet Relay Chat"},
        {"Add your SSH key before you push.", "SSH", "Secure Shell"},
        {"Optical glyph parsing (OGP) reads the screen, and OGP is quick.", "OGP",
         "Optical glyph parsing"},
    };
    for (const auto& [text, spelling, full] : known) {
        const auto got = sense(text, spelling);
        check(sameLetters(got.full, full),
              QString("%1 in \"%2\" is %3, got %4").arg(spelling, text, full, got.full));
    }
    const auto megabyte = sense("The installed reader uses 177 MB of memory.", "MB");
    check(!megabyte.meaning.isEmpty() || !megabyte.note.isEmpty() || !megabyte.untranslated().isEmpty(),
          "a unit is explained");
    check(sense("The DNA of the cell was damaged.", "DNA").meaning != "aDN",
          "initials keep their capitals");
    check(acronyms(line("PLEASE READ THIS NOTE BEFORE YOU START")).isEmpty(),
          "a heading in capitals has no acronyms");
    check(acronyms(line("Open the app and tap the button.")).isEmpty(),
          "a word that is translated like one is no acronym");
    check(acronyms(line("It is so good that we all saw it at once.")).isEmpty(),
          "plain words are no acronyms");
    check(sense("The MB of the board has a scratch.", "MB").full != "megabyte",
          "a unit needs a number");

    const struct {
        const char *text, *word, *meaning;
    } meanings[] = {
        {"She works at a bank in the city.", "bank", "financial institution"},
        {"We sat on the bank of the river.", "bank", "sloping land"},
        {"The film was released in May, and the prisoner was released from jail.", "released", "free"},
        {"The coach told the players to run faster.", "coach", "trainer"},
        {"Turn off the light before you leave.", "light", "source of illumination"},
        {"The box is light enough to carry.", "light", "not heavy"},
        {"He is a major in the army.", "major", "military officer"},
        {"Smoking is a major cause of cancer.", "major", "greater in importance"},
    };
    for (const auto& [text, word, meaning] : meanings) {
        const auto got = explained(text, word).meaning;
        check(got.contains(meaning),
              QString("%1 in \"%2\" means %3, got %4").arg(word, text, meaning, got));
    }
    const auto charged = explained("The hotel charged me fifty dollars for the room.", "charged");
    check(charged.head == "charge" && charged.type == "v" && charged.sound.startsWith("tʃ"),
          "a form shows the word it belongs to and how that sounds");
    check(explained("He will lead the team to victory.", "lead").sound.isEmpty(),
          "a word with two pronunciations shows none");
    check(explained("The house is as old as the church.", "as").meaning.isEmpty(),
          "a small word is no symbol");

    if (!failures)
        QTextStream(stdout) << "PASS" << Qt::endl;
    return failures ? 1 : 0;
}
