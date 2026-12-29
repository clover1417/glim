#include "offline.h"
#include "acronyms.h"
#include "explanation.h"
#include "lexicon.h"
#include "phrases.h"
#include "translation.h"
#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QSqlDatabase>
#include <QTemporaryDir>
#include <QTextStream>
#include <QThread>
#include <algorithm>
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
} // namespace
int main(int argc, char** argv) {
    QCoreApplication app(argc, argv);
    QTemporaryDir profile;
    if (!profile.isValid() || !QDir(profile.path()).mkdir("glim") ||
        !qputenv("XDG_CONFIG_HOME", profile.path().toUtf8()))
        return 1;
    QFile custom(profile.filePath("glim/terminology.conf"));
    if (!custom.open(QIODevice::WriteOnly | QIODevice::NewOnly))
        return 1;
    custom.write("[game]\nbegins = starts | khởi động\n");
    custom.close();
    const auto connections = QSqlDatabase::connectionNames();
    std::unique_ptr<QThread> reader(QThread::create([] {
        Offline::shared().prepare(line("The reader starts on its own thread."));
        localEntry("reader");
    }));
    reader->start();
    reader->wait();
    check(QSqlDatabase::connectionNames() == connections, "the reader releases its own dictionary");
    const auto& offline = Offline::shared();
    if (!offline.available() || !taggerReady() || !dictionaryReady()) {
        QTextStream(stderr) << "FAIL: offline data is missing" << Qt::endl;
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

    Translation local;
    local.setOnline(false);
    local.connect();
    auto lookup = [&](const QString& text, int index) {
        const auto block = line(text);
        Gloss selected;
        local.translate(block, [&](const Page& page) {
            selected = page.glosses.value(index);
            check(!selected.word.isEmpty() && selected.word == block.words.at(index).text,
                  "missing word in " + text);
            check(!selected.contextual.isEmpty() &&
                      page.translated.contains(selected.contextual, Qt::CaseInsensitive),
                  "headline absent from sentence: " + selected.contextual + " in " + page.translated);
        });
        return selected;
    };
    const struct {
        const char* text;
        int index;
        const char* accepted;
    } headlines[] = {
        {"She deposited cash at the bank yesterday.", 5, "ngân hàng"},
        {"We sat on the bank of the river.", 4, "bờ"},
        {"The lawyer needs a watertight argument.", 4, "chặt chẽ"},
        {"The contract is watertight.", 3, "chặt chẽ"},
        {"The contract specifies a watertight seal.", 4, "kín nước"},
        {"The ship has a watertight door.", 4, "kín nước"},
        {"The canoe drifted toward the muddy bank of the river.", 6, "bờ"},
        {"A single light illuminated the room.", 2, "ánh sáng|đèn"},
        {"The empty suitcase was light enough for a child to lift.", 4, "nhẹ"},
        {"A bat flew out of the cave at dusk.", 1, "dơi"},
        {"He swung the baseball bat and hit the ball.", 4, "gậy|chày"},
        {"A hungry mouse ate the cheese.", 2, "chuột"},
        {"Click the right mouse button to open the menu.", 3, "chuột"},
        {"A construction crane lifted the steel beams.", 2, "cần cẩu|cẩu"},
        {"A white crane landed beside the lake.", 2, "sếu"},
        {"The flowers bloom in spring.", 4, "xuân"},
        {"The broken spring inside the mattress poked my back.", 2, "lò xo"},
        {"Save the file before closing the editor.", 2, "tệp|tập tin|tài liệu|hồ sơ|file"},
        {"Use a metal file to smooth the rough edges.", 3, "dũa|giũa"},
        {"The football match ended in a draw.", 2, "trận"},
        {"She struck a match to light the candle.", 3, "diêm"},
        {"The bark of this tree is thick and rough.", 1, "vỏ"},
        {"The dogs bark whenever someone knocks.", 2, "sủa"},
        {"A seal swam beneath the ice.", 1, "hải cẩu|chó biển"},
        {"Please seal the envelope before mailing it.", 1, "niêm phong|dán|bịt|kín|đóng kín"},
    };
    int hits = 0;
    for (const auto& [text, index, accepted] : headlines) {
        const auto got = lookup(text, index).contextual;
        const auto options = QString(accepted).split('|');
        const bool hit = std::ranges::any_of(
            options, [&](const auto& term) { return got.contains(term, Qt::CaseInsensitive); });
        hits += hit;
        check(hit, QString("%1 expected %2, got %3").arg(text, accepted, got));
    }
    QTextStream(stdout) << "Offline headlines " << hits << "/" << std::size(headlines) << Qt::endl;

    auto explained = [&](const QString& text, int index) { return explain(lookup(text, index)); };
    check(explained("His argument was watertight.", 3).meaning == "without flaws or loopholes",
          "an adjective uses the definition paired with its contextual translation");
    const auto weather = "Farmers in the valley harvest their rice before the heavy rain begins.";
    const auto cues = phrases(line(weather));
    check(cues[9].text == "the heavy rain" && cues[9].note.contains("rain") && cues[11].part == "v",
          "an adjective describes its subject noun, without the following verb");
    check(lookup(weather, 11).original == "bắt đầu", "a verb retains its dictionary role");
    local.translate(line("They light the light."), [&](const Page& page) {
        check(page.glosses[1].original.startsWith("thắp sáng") &&
                  page.glosses[3].original == "ánh sáng",
              "identical words can have different standalone meanings in the same sentence");
    });
    auto game = line(weather);
    game.game = true;
    local.translate(game, [&](const Page& page) {
        check(page.glosses[11].original == "khởi động" && page.glosses[11].expansion == "starts",
              "a custom term takes priority over a dictionary verb");
    });
    const auto service =
        Translation::parse(line("It begins."), QJsonArray{"Nó <a i=1>bắt đầu</a>.", "nó", "khởi đầu"});
    check(service.glosses.value(1).original == "khởi đầu", "keep the service's standalone answer");
    const auto pronouns = "I told them it was mine and they asked us why.";
    local.translate(line(pronouns), [&](const Page& page) {
        const auto& words = page.glosses;
        check(words[0].original == "tôi" && words[3].original == "nó" &&
                  words[5].original == "của tôi" && words[9].original == "chúng tôi",
              "pronouns use grammatical meanings instead of names, symbols or acronyms");
        check(words[3].contextual == "đó" && words[9].contextual == "chúng tôi" &&
                  words[5].part == "pron" && words[5].note.isEmpty() &&
                  explain(words[5]).head.isEmpty(),
              "pronouns keep their aligned translation and exclude unrelated noun senses");
    });
    const auto question = "Who told me he asked us?";
    check(lookup(question, 2).original == "tôi" && lookup(question, 3).original == "anh ấy" &&
              explained(question, 0).head.isEmpty(),
          "ordinary pronouns cannot refer to a state, an element or an organization");
    local.translate(line("Our IT department manages the servers."), [&](const Page& page) {
        check(sameLetters(page.glosses[1].expansion, "information technology"),
              "an acronym keeps its expansion even if its spelling matches a pronoun");
    });
    check(lookup("We found a gold mine.", 4).original == "mỏ" &&
              lookup("They mine coal.", 1).original.startsWith("khai thác"),
          "a possessive homograph can also be a noun or a verb");
    check(lookup("Mine is red, yours is blue.", 0).part == "pron",
          "a bare possessive can be the subject of its clause");
    check(phrases(line("The strong smell disappears."))[3].part == "v",
          "a singular subject can end in a noun after a modifier");
    check(phrases(line("We admired the tall pine trees."))[3].text == "the tall pine trees",
          "a plural compound remains intact in object position");
    const auto twice = "The film was released in May, and the prisoner was released from jail.";
    const struct {
        const char* text;
        int index;
        const char* meaning;
    } meanings[] = {
        {weather, 9, "degree or quantity"},
        {"The heavy box fell from the shelf.", 1, "physical weight"},
        {"The strong smell disappears.", 1, "not faint"},
        {"She works at a bank in the city.", 4, "financial institution"},
        {"We sat on the bank of the river.", 4, "sloping land"},
        {twice, 3, "public"},
        {"The studio released a new film yesterday.", 2, "public"},
        {twice, 10, "free from confinement"},
        {"The coach told the players to run faster.", 1, "trainer"},
        {"Turn off the light before you leave.", 3, "source of illumination"},
        {"She turned the light off.", 3, "source of illumination"},
        {"The box is light enough to carry.", 3, "not heavy"},
        {"He is a major in the army.", 3, "military officer"},
        {"Smoking is a major cause of cancer.", 3, "greater in importance"},
        {"A bat flew out of the cave at dusk.", 1, "mammal"},
        {"He swung the baseball bat and hit the ball.", 4, "implement"},
        {"A hungry mouse ate the cheese.", 2, "rodent"},
        {"Save the file before closing the editor.", 2, "records"},
    };
    for (const auto& [text, index, meaning] : meanings) {
        const auto got = explained(text, index).meaning.section(" / ", 0, 0);
        check(got.contains(meaning),
              QString("word %1 in %2 means %3, got %4").arg(index).arg(text, meaning, got));
    }
    const struct {
        const char* text;
        int index;
        const char* unrelated;
    } gaps[] = {
        {"A construction crane lifted the steel beams.", 2, "writer|poet|constellation"},
        {"A white crane landed beside the lake.", 2, "writer|poet|constellation"},
        {"The dogs bark whenever someone knocks.", 2, "unfriendly|tree|cover"},
        {"A seal swam beneath the ice.", 1, "fastener|pelt|device"},
        {"The baseball player dropped his bat.", 5, "turn trying"},
        {"Use a metal file to smooth the rough edges.", 3, "records|smooth with a file"},
    };
    for (const auto& [text, index, unrelated] : gaps) {
        const auto got = explained(text, index);
        const auto terms = QString(unrelated).split('|');
        check(!got.head.isEmpty() && !got.alternatives.isEmpty() &&
                  std::ranges::none_of(terms,
                                       [&](const auto& term) { return got.meaning.contains(term); }),
              QString("unsupported English sense in %1: %2").arg(text, got.meaning));
    }
    check(lookup("A crane flew over the marsh.", 1).contextual.contains("sếu"),
          "a preposition cannot compete with a verb and a habitat");
    check(lookup("The crane raised a heavy load over the water.", 1).contextual.contains("cẩu"),
          "words indicating lifting outweigh one habitat clue");
    check(lookup("A white crane lifted the steel beams.", 2).contextual.contains("cẩu"),
          "conflicting evidence leaves an existing machine translation alone");
    check(lookup("We bought the mattress last spring.", 5).contextual.contains("xuân"),
          "a time expression keeps its preposition");
    check(lookup("She struck a match to light the candle.", 3).sentence.contains("que diêm để"),
          "changing a noun preserves the neighboring words");
    check(lookup("Save the image file with the white edges.", 3).contextual.contains("tệp"),
          "a single weak hint does not override the model");

    const auto charged = explained("The hotel charged me fifty dollars for the room.", 2);
    check(charged.head == "charge" && charged.type == "v" && charged.sound.startsWith("tʃ"),
          "a form shows the word it belongs to and how that sounds");
    check(explained("He will lead the team to victory.", 2).sound.isEmpty(),
          "a word with two pronunciations shows none");
    check(explained("The house is as old as the church.", 3).meaning.isEmpty(),
          "a small word is no symbol");

    bool resolved = false, defined = false;
    local.translate(thread, [&](const Page& page) {
        resolved = page.glosses.size() == thread.words.size() && !page.glosses.first().draft &&
                   !page.translated.isEmpty();
    });
    local.define("unlisted", [&](const Definition& entry) { defined = entry.original.isEmpty(); });
    check(resolved && defined && local.requests == 0, "local mode resolves text without web requests");

    if (!failures)
        QTextStream(stdout) << "PASS" << Qt::endl;
    return failures ? 1 : 0;
}
