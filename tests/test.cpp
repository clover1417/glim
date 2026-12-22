#include "card.h"
#include "lexicon.h"
#include "lookups.h"
#include "phrases.h"
#include "reader.h"
#include "terminology.h"
#include "translation.h"
#include <QApplication>
#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QPainter>
#include <QTemporaryDir>
#include <QTextStream>

using namespace glim;
static void check(bool pass, const char* message) {
    if (!pass) {
        QTextStream(stderr) << "FAIL: " << message << Qt::endl;
        std::exit(1);
    }
}
Block line(const QString& text) {
    Block b;
    for (auto word : text.split(' '))
        b.append(word, QRect(10 + b.text.size() * 10, 10, word.size() * 10, 18));
    return b;
}
int main(int argc, char** argv) {
    Q_INIT_RESOURCE(defaults);
    QApplication app(argc, argv);
    QString err;
    auto source = templateText();
    check(!source.isEmpty(), "configuration resources");
    auto cfg = parseConfig(source, err);
    check(cfg && cfg->silver.hold == "Alt" &&
              std::none_of(cfg->apps.begin(), cfg->apps.end(), [](const auto& p) { return p.enabled; }),
          "the shipped settings only add applications to leave them alone");
    check(!cfg->profile("BITWARDEN").enabled && !cfg->profile("org.kde.kwalletmanager").enabled &&
              cfg->profile("firefox").enabled && cfg->profile("firefox").delay == 150 &&
              cfg->profile("steam_app_1", true).delay == 0,
          "password managers are off by default and names ignore case");
    check(!parseConfig(source + "\n[app:*]\nhold = Ctrl+Alt", err), "no wildcard");
    check(!parseConfig(source + "\n[app:Demo]\nhold = Q", err), "unsupported modifier");
    check(!parseConfig("[widget]\naccent=#182029", err), "contrast");
    check(!parseConfig("[silver]\ninterval_ms=0", err), "no busy polling");
    auto updated = replaceFields(source + "\n[app:Demo]\nhold = Ctrl+Alt\n",
                                 {{"widget/scale", "1.25"}, {"silver/hold", "Alt+Shift"}});
    cfg = parseConfig(updated, err);
    check(cfg && cfg->style.scale == 1.25 && !cfg->apps["Demo"].right &&
              cfg->silver.hold == "Alt+Shift",
          "profile independence");
    check(updated.contains("# All other apps"), "comments preserved");
    auto custom = replaceFields(source, {{"app:firefox/hold", "Ctrl+Shift+K"},
                                         {"app:firefox/expand", "P"},
                                         {"app:firefox/mode", "document"},
                                         {"app:Editor/enabled", "false"}});
    cfg = parseConfig(custom, err);
    check(cfg && cfg->native && cfg->standard.delay == 150 && cfg->standard.hold == "Alt" &&
              cfg->standard.screenshot == "F8" && cfg->standard.expand == "F6" &&
              !cfg->standard.right && cfg->standard.enabled && cfg->silver.hold == "Alt" &&
              cfg->silver.right && cfg->apps["firefox"].mode == "document" &&
              triggerOf(cfg->apps["firefox"].hold) == "K" &&
              modifiersOf(cfg->apps["firefox"].hold) == "Ctrl+Shift" &&
              cfg->apps["firefox"].expand == "P" && !cfg->apps["Editor"].enabled,
          "independent application profiles");
    cfg = parseConfig(removeSection(custom, "app:firefox"), err);
    check(cfg && !cfg->apps.contains("firefox") && cfg->apps.contains("Editor") &&
              cfg->apps.contains("Bitwarden"),
          "remove only requested profile");
    cfg = parseConfig("[app:Editor]\nmode=game\n[default]\nhold=Alt+K\nexpand=D", err);
    check(cfg && cfg->apps["Editor"].hold == "Alt+K" && cfg->apps["Editor"].expand == "D",
          "inherit missing defaults regardless of section order");
    check(!parseConfig("[default]\nhold=Ctrl+Ctrl", err), "repeated modifier");
    check(!parseConfig("[default]\nhold=Alt+G\nexpand=G", err), "lookup and detail trigger collision");
    check(!parseConfig("[silver]\nexpand=F8\nscreenshot=F8", err), "screenshot shortcut collision");
    auto oldKeys = parseConfig(
        "[silver]\nexpand=F8\n[default]\nscreenshot=F10\n[app:Browser]\nmode=document", err);
    check(oldKeys && oldKeys->silver.expand == "F8" && oldKeys->silver.screenshot != "F8" &&
              oldKeys->apps["Browser"].screenshot == "F10",
          "retain old shortcuts and inherit screenshot keys");
    check(!parseConfig("[app:bad/key]\nhold=Alt", err), "malformed app ID");
    check(!parseConfig("[general]\nhold=Alt", err), "unknown general key");
    check(taggerReady(), "local phrase model");
    Block spaced;
    spaced.append("moving", QRect(10, 20, 50, 20));
    spaced.append("text", QRect(70, 20, 35, 20));
    spaced.append("column", QRect(154, 20, 50, 20));
    check(spaced.indexAt({64, 30}) == 0 && spaced.indexAt({65, 30}) == 1 &&
              spaced.indexAt({130, 30}) == -1,
          "small spaces stay selectable without jumping across separate labels");
    auto acronym = line("his DMG");
    auto normal = Terminology(acronym);
    auto documentKey = Terminology::cacheKey(acronym);
    acronym.game = true;
    auto gaming = Terminology(acronym);
    check(localEntry("his", phrases(acronym).first().part).original.isEmpty(),
          "a pronoun cannot take the plural sense of a noun");
    {
        QTemporaryDir temp;
        auto original = qgetenv("XDG_CONFIG_HOME");
        check(temp.isValid(), "isolated terminology directory");
        qputenv("XDG_CONFIG_HOME", temp.path().toUtf8());
        auto dir = QFileInfo(configPath()).dir();
        check(dir.mkpath("."), "temporary profile");
        QFile overrideFile(dir.filePath("terminology.conf"));
        check(overrideFile.open(QIODevice::WriteOnly | QIODevice::NewOnly), "new override file");
        overrideFile.write("[game]\nABC = test term | thuật ngữ thử nghiệm\nDMG = -\n");
        overrideFile.close();
        auto custom = line("ABC");
        check(Terminology(custom).body == "ABC", "document ignores game terms");
        custom.game = true;
        check(Terminology(custom).body == "test term" && Terminology(acronym).body == "his DMG",
              "override or disable terminology without code changes");
        if (original.isNull())
            qunsetenv("XDG_CONFIG_HOME");
        else
            qputenv("XDG_CONFIG_HOME", original);
    }
    check(normal.body == "his DMG" && gaming.body == "his damage" &&
              documentKey != Terminology::cacheKey(acronym),
          "domain isolation");
    auto combat = Translation::parse(
        acronym, QJsonArray{QJsonArray{QJsonArray{"thiệt hại của anh ấy\n", "his damage\n"},
                                       QJsonArray{"của anh ấy\n", "his\n"},
                                       QJsonArray{"thiệt hại\n", "damage\n"},
                                       QJsonArray{"thiệt hại của anh ấy", "his damage"}}});
    check(combat.glosses.size() == 2 && combat.glosses.last().contextual == "sát thương" &&
              combat.glosses.last().usage == "sát thương của anh ấy" &&
              combat.glosses.last().expansion == "damage" &&
              combat.glosses.last().phrase == "his DMG" && combat.glosses.last().focus == 4 &&
              combat.glosses.last().length == 3,
          "use domain sense with the verbatim acronym and English expansion");
    check(Terminology(line("Open the .dmg file.")).body == "Open the .dmg file.",
          "document file extension");
    auto instruction = phrases(line("Reconstruct the scene with Cognito"));
    check(instruction[0].text == "Reconstruct the scene" &&
              instruction[1].text == instruction[0].text &&
              instruction[2].text == instruction[0].text && instruction[3].text == "with Cognito",
          "imperative and complete object");
    auto action = line("Reconstruct the scene");
    auto shortReading = interpret(action, "Dựng lại cảnh",
                                  {{"reconstruct", "xây dựng lại"},
                                   {"scene", "bối cảnh"},
                                   {"reconstruct the scene", "dựng lại cảnh"}});
    check(shortReading.glosses[2].contextual == "cảnh" &&
              shortReading.glosses[2].original == "bối cảnh",
          "match an attested alternative in the action instead of the standalone gloss");
    auto precise = interpret(action, "Dựng lại hiện trường",
                             {{"reconstruct", "xây dựng lại"}, {"scene", "bối cảnh"}});
    check(precise.glosses[2].contextual == "hiện trường" && precise.glosses[0].contextual == "Dựng lại",
          "a complete dictionary sense can also anchor its adjacent verb");
    auto multi = line("ATK and HP.");
    multi.game = true;
    check(Terminology(multi).body == "attack and health points.",
          "multiword expansion retains punctuation");
    for (auto example : QStringList{"a plenty of time", "plenty of time", "a lot of friends",
                                    "the end of the road", "a couple of minutes"}) {
        auto cues = phrases(line("They have " + example + "."));
        for (int i = 2; i < cues.size(); ++i)
            check(cues[i].text == example && cues[i].text.mid(cues[i].start, cues[i].length) ==
                                                 example.section(' ', i - 2, i - 2),
                  "a noun and its of-complement agree at every pointer position");
    }
    for (const auto& cue : phrases(line("Detective and Doctor")))
        check(cue.text == "Detective and Doctor", "coordinated nouns in a short title stay together");
    for (const auto& cue : phrases(line("Rank 2")))
        check(cue.text == "Rank 2", "number belongs to the label");
    auto buildPhrase = phrases(line("They build resistance to infection."))[1];
    check(buildPhrase.part == "v" &&
              localEntry("build", buildPhrase.part).original.startsWith("xây dựng"),
          "prefer the local verb sense when build is a verb");
    check(dictionaryReady() && localEntry("laboratories").original == "phòng thí nghiệm" &&
              localEntry("unpacked").original.contains("hành lý") &&
              localEntry("watertight").original == "kín nước",
          "local standalone senses include inflections");
    auto b = line("My conclusion should be watertight, unless the evidence changes.");
    auto page = interpret(b, "Kết luận của tôi phải chắc chắn, trừ khi bằng chứng thay đổi.",
                          {{"conclusion", "kết luận"},
                           {"my", "của tôi"},
                           {"watertight", "kín nước"},
                           {"unless", "trừ khi"}});
    auto g = page.glosses.at(4);
    check(g.contextual == "chắc chắn" && g.original == "kín nước", "figurative sense");
    check(g.before + g.word + g.after == b.text && g.phrase == "should be watertight" &&
              g.phrase.mid(g.focus, g.length) == "watertight" && g.usage.isEmpty(),
          "verbatim predicate, full sentence retained for expansion");
    const auto office = line("Well, my office is, and it's already unpacked and prepared. I should "
                             "head back and start the analysis right away.");
    const auto unpack = interpret(office,
                                  "Vâng, văn phòng của tôi đã có sẵn và nó đã được dọn dẹp và chuẩn bị "
                                  "sẵn sàng. Tôi nên quay lại và bắt đầu phân tích ngay lập tức.",
                                  {{"my", "của tôi"},
                                   {"office", "văn phòng"},
                                   {"unpacked", "giải nén"},
                                   {"prepared", "chuẩn bị sẵn sàng"},
                                   {"already unpacked", "đã giải nén rồi"},
                                   {"head back", "quay lại"},
                                   {"right away", "ngay lập tức"},
                                   {"analysis", "phân tích"},
                                   {"start", "bắt đầu"}});
    const auto moved = unpack.glosses[7];
    check(moved.contextual == "dọn dẹp" && moved.usage == "đã được dọn dẹp" &&
              moved.original == "giải nén" && moved.phrase == "already unpacked",
          "office sense wins over the isolated digital sense");
    check(unpack.glosses[12].contextual == "quay lại" && unpack.glosses[13].phrase == "head back" &&
              unpack.glosses[19].contextual == "ngay lập tức",
          "multiword meaning with no one-to-one alignment");
    for (const auto& item : unpack.glosses)
        check(!item.contextual.contains("văn phòng của tôi đã") &&
                  !item.contextual.contains("Tôi nên quay lại"),
              "no sentence as a word gloss");
    auto clinic = line("It must be identified on a proper laboratory table. Alas, this humble clinic "
                       "of mine is not furnished for this task.");
    auto doctor = interpret(clinic,
                            "Nó phải được xác định trên một bàn thí nghiệm thích hợp. Than ôi, phòng "
                            "khám khiêm tốn này của tôi không được trang bị cho nhiệm vụ này.",
                            {{"proper", "thích hợp"},
                             {"table", "bàn"},
                             {"laboratory", "phòng thí nghiệm"},
                             {"a proper laboratory table", "một bàn thí nghiệm thích hợp"},
                             {"this", "cái này"},
                             {"humble", "khiêm tốn"},
                             {"clinic", "phòng khám"},
                             {"task", "nhiệm vụ"},
                             {"this task", "nhiệm vụ này"}});
    const auto lab = doctor.glosses[7], humble = doctor.glosses[11], that = doctor.glosses[19];
    check(lab.contextual == "thí nghiệm" && lab.usage == "bàn thí nghiệm thích hợp" &&
              lab.phrase.mid(lab.focus, lab.length) == "laboratory table" && !lab.note.isEmpty(),
          "noun compound in a reordered phrase");
    check(humble.usage == "phòng khám khiêm tốn" && humble.phrase == "humble clinic" &&
              humble.phrase.mid(humble.focus, humble.length) == "humble",
          "adjective with noun");
    check(that.contextual == "cái này" && that.usage == "nhiệm vụ này" && that.phrase == "this task" &&
              that.phrase.mid(that.focus, that.length) == "this" && doctor.glosses[20].focus == 5 &&
              doctor.glosses[10].phrase != that.phrase,
          "repeated determiners and exact hovered position");
    auto ambiguous =
        interpret(office, "Cả câu không khớp với số câu tiếng Anh.", {{"unpacked", "giải nén"}});
    check(ambiguous.glosses[7].contextual == "giải nén" && ambiguous.glosses[7].usage.isEmpty(),
          "incompatible sentence boundaries fall back to standalone");
    auto unresolved = interpret(office, "Bản dịch chưa thể ghép với từ nào. Câu thứ hai cũng vậy.", {});
    check(unresolved.glosses[7].contextual.isEmpty(), "ambiguous gaps never become a clause");
    auto second = line("The container is watertight.");
    check(interpret(second, "Hộp kín nước.", {{"watertight", "kín nước"}}).glosses[3].contextual ==
              "kín nước",
          "same word different context");
    auto bank = line("The bank closed. The river bank eroded.");
    auto senses = interpret(
        bank, "Ngân hàng đóng cửa. Bờ sông bị xói mòn.",
        {{"bank", "ngân hàng"}, {"closed", "đóng cửa"}, {"river", "sông"}, {"eroded", "bị xói mòn"}});
    check(senses.glosses[1].contextual == "Ngân hàng" && senses.glosses[5].contextual == "Bờ",
          "repeated surface form");
    auto test = line("I have faith in your judgement.");
    QJsonArray data{
        QJsonArray{QJsonArray{"Tôi có niềm tin vào sự phán xét của bạn.\n", test.text + "\n"},
                   QJsonArray{"có\n", "have\n"}, QJsonArray{"đức tin\n", "faith\n"},
                   QJsonArray{"của bạn\n", "your\n"}, QJsonArray{"sự phán xét", "judgement"}}};
    auto faith = Translation::parse(test, data).glosses[2];
    check(faith.contextual == "niềm tin" && faith.original == "đức tin", "contextual gap");
    check(Translation::parse(test, {}).glosses.empty(), "bad network payload");
    check(Translation::parse(test, QJsonArray{QJsonArray{QJsonArray{"unrelated", "text"}}})
              .glosses.empty(),
          "reject unsegmented response");
    check(test.indexAt(test.words[2].box.center()) == 2 && test.indexAt({-20, -20}) < 0, "hit-testing");
    Reader reader;
    check(reader.available(), "Tesseract model");
    QImage pic(1100, 180, QImage::Format_RGB32);
    pic.fill(QColor("#191927"));
    QPainter p(&pic);
    QFont font("Noto Sans");
    font.setPixelSize(24);
    p.setFont(font);
    p.setPen(Qt::white);
    p.drawText(100, 42, "This is a separate conversation.");
    p.drawText(100, 106, "There was a mistake in the report,");
    p.drawText(100, 139, "but the evidence was clear.");
    p.end();
    auto block = reader.read({pic, {}, QPoint(274, 99)});
    check(block.text.contains("mistake") && block.text.contains("evidence") &&
              !block.text.contains("separate"),
          "wrap and speaker boundary");
    pic.fill(QColor("#191927"));
    QPainter videoLine(&pic);
    videoLine.setFont(font);
    videoLine.setPen(Qt::white);
    videoLine.drawText(100, 90, "Reagpstruct the scene with Cognito");
    videoLine.end();
    auto pointerX = 100 + QFontMetrics(font).horizontalAdvance("Reagpstruct the sc");
    auto noisy = reader.read({pic, {}, QPoint(pointerX, 82), false, true});
    check(noisy.indexAt({pointerX, 82}) >= 0 &&
              (noisy.quality < 78 || !noisy.text.contains("Reagpstruct")),
          "a suspect leading token needs confirmation even when the selected word is clear");
    QImage panel(1920, 216, QImage::Format_RGB32);
    panel.fill(QColor("#1C2134"));
    QPainter ui(&panel);
    ui.fillRect(645, 0, 100, 216, Qt::white);
    ui.fillRect(48, 82, 524, 1, Qt::white);
    font.setPixelSize(16);
    ui.setFont(font);
    ui.setPen(QColor("#898B9B"));
    ui.drawText(100, 113, "We have plenty of");
    ui.drawText(100, 136, "time to investigate.");
    ui.setPen(QColor("#b2a784"));
    ui.drawText(100, 36, "Evidence");
    ui.setPen(Qt::white);
    ui.drawText(100, 186, "Continue");
    ui.end();
    for (auto [pt, word] : QList<QPair<QPoint, QString>>{{{122, 31}, "evidence"},
                                                         {{184, 109}, "plenty"},
                                                         {{117, 131}, "time"},
                                                         {{142, 181}, "continue"}}) {
        auto region = reader.read({panel, {}, pt});
        int hit = region.indexAt(pt);
        check(hit >= 0 && region.words[hit].key() == word,
              "faint UI text next to an icon or horizontal border");
        if (word == "plenty" || word == "time")
            check(phrases(region)[hit].text == "plenty of time",
                  "two-line paragraph preserves the expression");
    }
    panel.fill(QColor("#141420"));
    QPainter lines(&panel);
    font.setPixelSize(24);
    lines.setFont(font);
    lines.setPen(Qt::white);
    lines.drawText(200, 80, "Inspect the labora-");
    lines.drawText(200, 114, "tory before leaving.");
    lines.end();
    auto split = reader.read({panel, {}, QPoint(215, 104)});
    int continuation = split.indexAt({215, 104});
    check(continuation >= 0 && split.words[continuation].key() == "laboratory" &&
              split.indexAt(split.words[continuation].box.center()) == continuation,
          "hyphenated line break keeps both pointer targets");
    auto face = Card::render(Style{}, g, false);
    auto big = Card::render(Style{}, g, true);
    check(face.width() <= 360 && big.height() > face.height(), "card sizing");
    check(face == Card::render(Style{}, sample(), false), "settings preview matches the game card");
    auto shortForm = g;
    shortForm.before = "should be ";
    shortForm.word = "watertight";
    shortForm.after.clear();
    check(face == Card::render(Style{}, shortForm, false), "hover uses only the short phrase");
    check(big != Card::render(Style{}, shortForm, true), "expanded card keeps the source clause");
    auto repeated = g;
    repeated.original = "Chắc chắn";
    auto only = g;
    only.original.clear();
    check(Card::render(Style{}, repeated, false) == Card::render(Style{}, only, false) &&
              Card::render(Style{}, repeated, true) != Card::render(Style{}, only, true),
          "shared meaning printed once on hover, always explicit in detail");
    Definition recovered;
    recovered.original = g.original;
    check(face == Card::render(Style{}, only, false, recovered),
          "standalone retry fills missing original");
    auto longBlock =
        line("She followed the winding path along the river all the way to the old bridge.");
    auto longPage = interpret(longBlock, "Cô ấy đi theo con đường ven sông đến cây cầu cũ.", {});
    for (const auto& item : longPage.glosses)
        check(item.before + item.word + item.after == longBlock.text, "no arbitrary word window");
    auto longGloss = longPage.glosses.first();
    longGloss.contextual = "Cô ấy";
    longGloss.original = "cô ấy";
    Style narrow;
    narrow.width = 260;
    auto last = longGloss;
    last.after.replace("bridge", "quay");
    check(Card::render(narrow, longGloss, false) == Card::render(narrow, last, false) &&
              Card::render(narrow, longGloss, true) != Card::render(narrow, last, true),
          "wrapped English keeps its final word in detail");
    {
        auto lookup = [](QString word, QString meaning, QString original, QString usage = {}) {
            Lookup item;
            item.gloss.word = word;
            item.gloss.contextual = meaning;
            item.gloss.original = original;
            item.gloss.usage = usage;
            item.gloss.focus = 3;
            item.entry.meaning = "definition of " + word;
            return item;
        };
        const QVector<Lookup> recent{
            lookup("task", "nhiệm vụ", "nhiệm vụ"), lookup("clinic", "phòng khám", "phòng khám"),
            lookup("watertight", "chắc chắn", "kín nước"),
            lookup("humble", "khiêm tốn", "khiêm tốn", "phòng khám khiêm tốn")};
        const auto picked = varied(recent, 3);
        check(picked.size() == 3 && picked[0].gloss.word == "task" &&
                  picked[1].gloss.word == "watertight" && picked[2].gloss.word == "humble",
              "the preview prefers different card layouts over the newest similar word");
        check(varied(recent, 9).size() == 4 && varied({}, 3).isEmpty(), "preview limits");
        const auto copy = lookupFrom(toJson(recent[3]));
        check(copy.gloss.usage == recent[3].gloss.usage && copy.gloss.focus == 3 &&
                  copy.entry.meaning == "definition of humble",
              "a lookup survives the trip to the settings window");
    }
    auto prior = line("noise the scene with mist");
    auto current = line("other the scene with haze");
    auto agreed = current.confirmedBy(prior, current.words[2].box.center());
    check(agreed.text == "the scene with" && agreed.indexAt(current.words[2].box.center()) == 1,
          "agree on a stationary hover despite changes on both edges");
    check(agreed.partial && agreed.isWeakReadOf(prior) && !prior.isWeakReadOf(agreed),
          "a shared fragment cannot replace its complete context");
    auto full = line("All Becomes Clear");
    Block tail;
    tail.append("comes", full.words[1].box.adjusted(20, 0, 0, 0));
    tail.append(full.words[2]);
    check(tail.isWeakReadOf(full) && !full.isWeakReadOf(full), "cropped letters at the pointer");
    tail.words[0].text = "moves";
    check(!tail.isWeakReadOf(full), "a different verb is not a fragment");
    auto shadow = line("ill Becomes Clear");
    shadow.words[0].confidence = 48;
    check(shadow.isWeakReadOf(full), "confidence in a noun must not certify a changed neighbour");
    shadow.words[0].confidence = 96;
    check(!shadow.isWeakReadOf(full), "a clear word change can replace the reading");
    prior.words[2].confidence = 27;
    check(current.confirmedBy(prior, current.words[2].box.center()).words.empty(),
          "do not confirm low confidence hits");
    auto video = line("Silver Palace - Multiplayer Mode Trailer \"House of Greed\"");
    const auto titleGloss =
        interpret(video,
                  "Đoạn giới thiệu chế độ nhiều người chơi của cung điện bạc \"ngôi nhà tham lam\"",
                  {{"mode", "chế độ"},
                   {"multiplayer", "nhiều người chơi"},
                   {"trailer", "xe kéo"},
                   {"multiplayer mode trailer", "đoạn giới thiệu chế độ nhiều người chơi"},
                   {"house of greed", "ngôi nhà của lòng tham"},
                   {"greed", "lòng tham"},
                   {"house", "nhà ở"},
                   {"of", "của"}})
            .glosses;
    for (const auto& item : titleGloss)
        check(!item.phrase.contains("Palace - Multiplayer") &&
                  !item.phrase.contains("Trailer \"House") && !item.usage.contains("cung điện bạc") &&
                  !item.contextual.contains("cung điện bạc"),
              "title boundaries prevent a complete headline in a compact gloss");
    const auto trailer = titleGloss[5], greed = titleGloss.last();
    check(trailer.phrase == "Multiplayer Mode Trailer" &&
              trailer.contextual.compare("đoạn giới thiệu", Qt::CaseInsensitive) == 0 &&
              trailer.phrase.mid(trailer.focus, trailer.length) == "Trailer" &&
              trailer.original == "xe kéo" && greed.phrase == "House of Greed" &&
              greed.phrase.mid(greed.focus, greed.length) == "Greed" &&
              greed.sentence.contains("cung điện bạc"),
          "separate title senses; preserve full detail");
    auto quoted = phrases(line("Archive Interview Trailer “Map of Stars”"));
    check(quoted.last().text == "Map of Stars" && quoted[2].text == "Archive Interview Trailer",
          "opening quote starts a new phrase");
    auto shortName = phrases(line("Reader’s choice of books"));
    check(shortName.last().text.contains("choice of books"), "internal possessive is not a boundary");
    auto poisoned = interpret(line("They saw the blue room."), "Họ đã thấy căn phòng màu xanh.",
                              {{"room", "phòng"}, {"the blue room", "Họ đã thấy căn phòng màu xanh."}});
    check(!poisoned.glosses.last().usage.contains("Họ đã thấy") &&
              !poisoned.glosses.last().contextual.contains("Họ đã thấy"),
          "reject a sentence returned as a phrase");
    auto complex = line("The international medical research laboratory safety committee met.");
    auto chunks = phrases(complex);
    check(chunks[4].text == "The international medical research laboratory safety committee",
          "long noun groups are not cut by a word window");
    auto shifted = g;
    shifted.before = "My ";
    shifted.word = "conclusion";
    shifted.after = " should be watertight,";
    check(big != Card::render(Style{}, shifted, true), "expanded lookup tracks the selected word");
    auto sameWord = g;
    sameWord.before = "I know what you ";
    sameWord.word = "know";
    sameWord.after = ".";
    sameWord.phrase = "I know what you know";
    sameWord.focus = 16;
    sameWord.length = 4;
    auto earlier = sameWord;
    earlier.focus = 2;
    earlier.before = "I ";
    earlier.after = " what you know.";
    for (bool expanded : {false, true})
        check(Card::render(Style{}, sameWord, expanded) != Card::render(Style{}, earlier, expanded),
              "underline distinguishes two occurrences of the same word");
    auto merged = Translation::parse(
        test, QJsonArray{
                  QJsonArray{QJsonArray{"Tôi có niềm tin vào sự phán xét của bạn.\n", test.text + "\n"},
                             QJsonArray{"có\nđức tin\n", "have\nfaith\n"}}});
    check(merged.glosses.at(2).original == "đức tin", "recover standalone words in merged segments");
    auto ink = [](const QImage& image, QColor color) {
        QRect pixels;
        for (int y = 0; y < image.height(); ++y)
            for (int x = 0; x < image.width(); ++x)
                if (image.pixel(x, y) == color.rgba())
                    pixels |= QRect(x, y, 1, 1);
        return pixels;
    };
    for (double scale : {0.75, 1.0, 1.5, 2.0}) {
        Style style;
        style.scale = scale;
        auto img = Card::render(style, g, false, {}, 1.25);
        auto primary = ink(img, style.accent);
        auto phrase = ink(img, style.muted);
        auto base = ink(img.copy(0, 0, img.width(), phrase.top() - qRound(style.size * scale * .55)),
                        style.foreground);
        check(primary.isValid() && base.isValid() && phrase.isValid() &&
                  primary.bottom() < base.top() && base.bottom() < phrase.top(),
              "order: contextual Vietnamese, original meaning, English cue");
        int underlineWidth = 0;
        for (int y = phrase.bottom() + 1; y < img.height(); ++y) {
            int run = 0;
            for (int x = phrase.right() + 1; x < img.width(); ++x) {
                run = qGray(img.pixel(x, y)) > 100 ? run + 1 : 0;
                underlineWidth = std::max(run, underlineWidth);
            }
        }
        check(underlineWidth > style.size * scale * 3, "visible underline beneath the selected phrase");
        check(primary.height() > base.height() && primary.height() > phrase.height(),
              "Vietnamese has visual priority across scales");
    }
    if (argc == 2) {
        face.save(QString(argv[1]) + "/small.png");
        Card::render(Style{}, lab, false, {}, 1.25).save(QString(argv[1]) + "/lab.png");
        Card::render(Style{}, moved, false, {}, 1.25).save(QString(argv[1]) + "/office.png");
        Card::render(Style{}, g, false, {}, 1.25).save(QString(argv[1]) + "/watertight.png");
        Card::render(Style{}, g, true, {}, 1.25).save(QString(argv[1]) + "/expanded.png");
        Card::render(Style{}, faith, false, {}, 1.25).save(QString(argv[1]) + "/faith.png");
        Card::render(narrow, longGloss, false, {}, 1.25).save(QString(argv[1]) + "/wrapped.png");
        Card::render(Style{}, repeated, false, {}, 1.25).save(QString(argv[1]) + "/same.png");
    }
    QTextStream(stdout) << "PASS" << Qt::endl;
}
