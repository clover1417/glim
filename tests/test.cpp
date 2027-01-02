#include "card.h"
#ifdef Q_OS_LINUX
#include "desktop/hyprland.h"
#include "desktop/niri.h"
#include "desktop/shared.h"
#include "desktop/sway.h"
#endif
#include "document.h"
#include "explanation.h"
#include "lexicon.h"
#include "lookups.h"
#include "meaning.h"
#include "phrases.h"
#include "reader.h"
#include "terminology.h"
#include "texttrack.h"
#include "translation.h"
#include "updates.h"
#include <QApplication>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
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
// Marked sentences below are recorded answers of the translation service.
Page read(const Block& b, const QString& marked, const QHash<QString, QString>& words = {}) {
    return interpret(b, Rendering::read(marked), words);
}
void wrappedParagraph(Reader& reader) {
    const auto page =
        QImage(QFileInfo(__FILE__).dir().filePath("pages/4.png")).convertToFormat(QImage::Format_RGB32);
    check(!page.isNull(), "paragraph screenshot");
    for (bool desktop : {false, true})
        for (auto point : {QPoint(523, 96), QPoint(872, 108)}) {
            const auto area = searchArea(page.size(), point);
            const auto block =
                reader.read({page.copy(area), area.topLeft(), point, false, desktop, true});
            check(block.text ==
                      "Considering the scale, some of these events may run without your conscious "
                      "permission. A hypothetical reality generated entirely within consciousness "
                      "could still contain things its observer desperately wishes to escape.",
                  "a short line in the margin does not cut off the next line of a paragraph");
        }
}
// Preserve the same glyphs and clipped baselines on every desktop. Asking Qt
// for a font by name can silently substitute a different face or hinting.
QImage paragraphImage(const QString& name) {
    auto image = QImage(QFileInfo(__FILE__).dir().filePath("paragraphs/" + name + ".png"));
    check(!image.isNull(), "paragraph image");
    return image.convertToFormat(QImage::Format_RGB32);
}
void paragraphEdges(Reader& reader) {
    const QStringList rows{"The old bridge across the river", "was already closed when we",
                           "finally arrived at the station", "after the long journey through",
                           "the valley in the evening."};
    QImage page;
    for (const QString& name : QStringList{"noto-22", "dejavu-28", "noto-28"}) {
        page = paragraphImage(name);
        const int size = name.section('-', 1).toInt();
        const int pitch = qRound(size * 1.75);
        for (auto [desktop, fallback] :
             {std::pair{false, false}, std::pair{false, true}, std::pair{true, true}})
            for (int row : {0, 2, 4}) {
                const QPoint point(170 + size * 2, 320 + row * pitch - size / 3);
                const auto area = searchArea(page.size(), point);
                Frame frame{page.copy(area), area.topLeft(), point, false, desktop, fallback};
                int captures = 0;
                const auto block = reader.read(frame, page.size(), [&](QRect rect) {
                    check(++captures == 1 && page.rect().contains(rect),
                          "only one wider capture inside the window");
                    return page.copy(rect);
                });
                check(captures == 1, "a cropped paragraph needs one follow-up");
                if (block.text != rows.join(' '))
                    QTextStream(stderr)
                        << name << " row " << row << (desktop ? " document: " : " game: ") << block.text
                        << Qt::endl;
                check(block.text == rows.join(' '), "hovering either end keeps the whole paragraph");
                check(frame.image.rect().translated(frame.origin).contains(block.bounds) &&
                          block.indexAt(point) >= 0,
                      "the longer reading still maps to the captured pixels and pointer");
            }
    }

    page = paragraphImage("noto-28");
    const QPoint point(226, 311);
    const auto area = searchArea(page.size(), point);
    Frame frame{page.copy(area), area.topLeft(), point, false, true, true};
    const auto gone = reader.read(frame, page.size(), [](QRect rect) {
        QImage blank(rect.size(), QImage::Format_RGB32);
        blank.fill(Qt::black);
        return blank;
    });
    check(gone.words.empty(), "a new empty frame invalidates the previous sentence");
    const auto same = reader.read(frame, page.size(), [&](QRect rect) {
        // A window at fractional scale resamples its glyphs when the crop changes size.
        QImage crop(rect.size(), QImage::Format_RGB32);
        crop.fill(QColor("#212332"));
        QPainter painter(&crop);
        painter.drawImage(area.topLeft() - rect.topLeft(), frame.image);
        painter.end();
        return crop.scaled(rect.size() * 1.25, {}, Qt::SmoothTransformation)
            .scaled(rect.size(), {}, Qt::SmoothTransformation);
    });
    check(same.text == rows.mid(0, 2).join(' '), "resampling intact lines keeps the reading");

    auto readRows = [&](const QString& image, const QStringList& text, bool paragraph = false) {
        page = paragraphImage(image);
        for (int i = 0; i < text.size(); ++i) {
            const QPoint pos(186, 313 + i * 39);
            const auto rect = searchArea(page.size(), pos);
            Frame sample{page.copy(rect), rect.topLeft(), pos, false, true, true};
            const auto block = reader.read(sample, page.size(), [&](QRect more) {
                check(paragraph, "an isolated row needs no second capture");
                return page.copy(more);
            });
            check(block.text == (paragraph ? text.join(' ') : text[i]),
                  "aligned text wraps within a panel and stops at its edge");
        }
    };
    readRows(
        "name",
        {"The first person to arrive was", "Sarah from the press office", "who waited at the station."},
        true);
    readRows("messages", {"please send me the address", "got it thanks"});
    readRows("buttons", {"play", "skip"});
    readRows("previews", {"We ran back to the station. Farmers in the valley harvest their",
                          "Farmers in the valley harvest their rice before the storm."});
}
void readingOrder(Reader& reader) {
    check(!endsSentence("Dr.") && !endsSentence("J.") && endsSentence("finished.") &&
              endsSentence("Why?"),
          "titles and initials do not end a sentence");
    auto boundary = [](const QString& first, const QString& second, int rows) {
        auto a = line(first), b = line(second);
        return joinRows(a, a.words.size(), b.words, a.bounds, b.bounds.translated(0, 34), rows);
    };
    check(boundary("Meet me at the office of Dr.", "Anderson this afternoon.", 2) == Join::Clear &&
              boundary("The trail led to", "New York City.", 2) == Join::Clear,
          "an unfinished sentence can wrap into a capitalized name");
    check(boundary("1. Open the gate", "2. Cross the bridge", 2) == Join::Separate &&
              boundary("Professor Lane:", "Look at the sky.", 2) == Join::Separate &&
              boundary("Create folder", "Rename folder", 3) == Join::Separate,
          "objectives, speaker names and actions remain separate");

    const auto prose = [](const QString& first, const QString& second) {
        auto a = line(first), b = line(second);
        return joinRows(a, a.words.size(), b.words, a.bounds, b.bounds.translated(0, 27), 3);
    };
    check(prose("she never explained", "why she left") != Join::Separate &&
              prose("The day we met", "Sarah we were") != Join::Separate,
          "an embedded question or a name alone does not start another message");
    auto note = line("meeting moved to noon");
    auto other = line("my private number is 1234.");
    check(joinRows(note, note.words.size(), other.words, note.bounds, other.bounds.translated(0, 45),
                   2) == Join::Separate,
          "a period alone cannot bridge a wide gap between unrelated rows");
    auto panel = paragraphImage("shaded");
    for (bool desktop : {true, false}) {
        const auto result = reader.read({panel, {}, {130, 66}, false, desktop, false});
        check(result.text ==
                  "We followed the narrow path to the river and waited for the morning train.",
              "a shaded panel retains the words at its low contrast end");
    }
    panel = paragraphImage("touching");
    const QStringList messages{"please send me the address", "got it thanks"};
    Recognizers engines;
    Frame frame{panel, {}, {114, 57}, false, true};
    const auto first = readDocument(engines, frame);
    check(first.text == messages[0], "adjacent messages with touching backgrounds stay apart");
    check(!engines.lines.isEmpty(), "clear strips are reusable");
    const auto key = engines.lines.keys().first();
    auto* cached = engines.lines.object(key);
    const auto original = *cached;
    cached->first().confidence = 87;
    frame.point = {116, 57};
    const auto repeat = readDocument(engines, frame);
    check(repeat.text == first.text && std::ranges::any_of(repeat.words,
                                                           [&](const Token& word) {
                                                               return word.text ==
                                                                          original.first().text &&
                                                                      word.confidence == 87;
                                                           }),
          "a second pointer position reuses the same strips");
    frame.point = {114, 89};
    check(readDocument(engines, frame).text == messages[1],
          "moving to the second message changes context");
    panel.fill(Qt::black);
    frame.image = panel;
    check(readDocument(engines, frame).words.isEmpty(), "a cleared panel cannot reuse cached words");
}
void movingHighlight() {
    auto before = line("Cross the bridge now");
    const auto point = before.words[2].box.center();
    QImage frame(300, 60, QImage::Format_RGB32);
    const QColor paper(100, 100, 100), ink(148, 67, 100);
    frame.fill(paper);
    QPainter p(&frame);
    p.setPen(ink);
    for (const auto& token : before.words)
        p.drawText(token.box, Qt::AlignCenter, token.text);
    p.end();
    TextTrack track(before, frame, {});
    Block clipped;
    for (int i = 1; i < before.words.size(); ++i)
        clipped.append(before.words[i]);
    clipped.partial = true;
    auto next = clipped;
    const auto original = frame.pixel(point);
    frame.setPixelColor(point, Qt::red);
    track.recover(next, before, point, frame, {});
    check(next.text == before.text && next.indexAt(point) == 2,
          "two matching anchors recover a dropped word that remains visible");
    frame.setPixel(point, original);
    check(track.compare(frame, {}) == Change::Stable, "the intact low-contrast panel is stable");
    p.begin(&frame);
    p.fillRect(before.words.first().box, paper);
    p.end();
    check(track.compare(frame, {}) != Change::Stable,
          "an erased equal-luminance word invalidates the card");
    next = clipped;
    track.recover(next, before, point, frame, {});
    check(next.text == clipped.text, "a removed word cannot return from an earlier frame");
}
void verticalStrokes(Reader& reader, Translation& offline) {
    const auto chat = QImage(QFileInfo(__FILE__).dir().filePath("../docs/discord.png"))
                          .convertToFormat(QImage::Format_RGB32);
    check(!chat.isNull(), "Discord screenshot");
    const QString first = "that's not what I mean", second = "why are you being so mean";
    for (bool desktop : {true, false}) {
        auto hover = [&](QPoint point, const QString& sentence, const QString& word,
                         const QString& meaning = {}) {
            const auto area = searchArea(chat.size(), point);
            auto block = reader.read({chat.copy(area), area.topLeft(), point, false, desktop, true});
            const int hit = block.indexAt(point);
            const bool joined = !desktop && sentence == second && block.text == first + ' ' + second;
            check((block.text == sentence || joined) && block.words.value(hit).text == word,
                  "each word keeps its whole Discord message");
            if (meaning.isEmpty())
                return;
            block.game = !desktop;
            Gloss selected;
            offline.translate(block, [&](const Page& page) { selected = page.glosses.value(hit); });
            check(selected.contextual == meaning, "the sense of mean fits the message");
        };
        hover({254, 405}, first, "mean", "có ý, định nói");
        hover({223, 405}, first, "I");
        hover({192, 405}, first, "what");
        hover({110, 405}, first, "that's");
        hover({290, 438}, second, "mean", "xấu tính");
    }
    const auto dir = QFileInfo(__FILE__).dir();
    auto fixture = [&](const QString& name) {
        auto image = QImage(dir.filePath("strokes/" + name + ".png"));
        check(!image.isNull(), "vertical stroke screenshot");
        return image.convertToFormat(QImage::Format_RGB32);
    };
    struct Buttons {
        int home, about, contact, bar;
    };
    for (bool desktop : {true, false}) {
        auto hover = [&](const QImage& image, int x, int y) {
            return reader.read({image, {}, {x, y}, false, desktop});
        };
        auto buttons = [&](const QImage& image, int y, Buttons x) {
            check(hover(image, x.home, y).text == "Home" && hover(image, x.about, y).text == "About" &&
                      hover(image, x.contact, y).text == "Contact" &&
                      hover(image, x.bar, y).words.isEmpty(),
                  "vertical bars keep neighbouring buttons apart");
        };
        auto cells = [&](const QImage& image, int y, int price, int amount) {
            check(hover(image, price, y).text == "Price" && hover(image, amount, y).text == "Amount",
                  "a thin border separates table cells");
        };
        // Each row keeps the original 500 by 120 crop and pointer positions.
        auto samples = [&](const QString& name, int y, int when, int how, int want, Buttons menu,
                           int price, int amount, int please, int wait, int cursor) {
            const auto image = fixture(name);
            auto row = [&](int i) { return image.copy(0, i * 120, 500, 120); };
            auto letter = [&](int i, int x, const QString& text, int index) {
                const auto block = hover(row(i), x, y);
                check(block.text == text && block.indexAt({x, y}) == index,
                      "a narrow capital I is selectable between words");
            };
            letter(0, when, "when I saw you", 1);
            letter(1, how, "how I feel", 1);
            letter(2, want, "This is what I want", 3);
            buttons(row(3), y, menu);
            cells(row(4), y, price, amount);
            const auto field = row(5);
            check(hover(field, please, y).text == "Please" && hover(field, wait, y).text == "wait" &&
                      hover(field, cursor, y).indexAt({cursor, y}) < 0,
                  "a text cursor is not a word");
        };
        samples("dejavu-14", 65, 74, 65, 119, {49, 103, 158, 78}, 44, 101, 51, 109, 80);
        samples("dejavu-18", 64, 86, 75, 144, {55, 124, 195, 92}, 48, 121, 57, 131, 94);
        samples("dejavu-28", 60, 118, 101, 209, {68, 177, 286, 126}, 58, 171, 72, 188, 130);
        samples("noto-14", 65, 72, 63, 112, {49, 102, 157, 77}, 44, 95, 50, 102, 76);
        buttons(fixture("arial-14"), 65, {48, 96, 146, 74});
        buttons(fixture("aptos-12"), 66, {45, 82, 122, 64});
        buttons(fixture("aptos-14"), 66, {48, 92, 139, 72});
        buttons(fixture("tahoma-18"), 64, {53, 119, 190, 88});
        cells(fixture("serif-18"), 64, 51, 126);
    }
}
#ifdef Q_OS_LINUX
// Hyprland lists its windows in no useful order.
void windowsOnHyprland() {
    const auto client = [](const char* name, int left, const char* more) {
        return QString(R"({"class":"%1","title":"","stableId":"%1","pid":7,"monitor":0,"mapped":true,
            "hidden":false,"pinned":false,"at":[%2,0],"size":[100,50],"focusHistoryID":1,
            "floating":false,"fullscreen":0,"workspace":{"id":1,"address":"1"},%3})")
            .arg(name)
            .arg(left)
            .arg(more);
    };
    const auto order = [&](const QStringList& clients, const char* special = "") {
        const auto monitor = QString(R"([{"id":0,"scale":1.25,"activeWorkspace":{"id":1,"address":"1"},
            "specialWorkspace":{"address":"%1"}}])")
                                 .arg(special);
        QStringList names;
        for (const auto& window : Hyprland::visible(
                 QJsonDocument::fromJson(("[" + clients.join(',') + "]").toUtf8()).array(),
                 QJsonDocument::fromJson(monitor.toUtf8()).array()))
            names << window.name;
        return names.join(' ');
    };
    const auto tiled = client("tiled", 0, R"("x":0)"),
               floating = client("floating", 0, R"("floating":true)"),
               full = client("full", 0, R"("fullscreen":2)"),
               scratch = client("scratch", 0, R"("workspace":{"address":"special:a"})"),
               away = client("away", 0, R"("workspace":{"id":2,"address":"2"})"),
               pinned = client("pinned", 0, R"("pinned":true,"floating":true)");
    check(order({floating, tiled}) == "tiled floating", "a floating window covers a tiled one");
    check(order({full, floating, tiled}) == "tiled floating full", "full screen covers the workspace");
    check(order({pinned, full}) == "full pinned", "a pinned window stays above full screen");
    check(order({scratch, tiled, away}) == "tiled", "windows of other workspaces are not on screen");
    check(order({scratch, full}, "special:a") == "full scratch", "a special workspace is on top");
}
QJsonDocument json(const char* text) {
    return QJsonDocument::fromJson(text);
}
void windowsOnSway() {
    const auto windows = Sway::visible(json(R"({"type":"root","nodes":[
        {"type":"output","scale":1.5,"nodes":[{"type":"workspace",
            "floating_nodes":[{"id":3,"pid":30,"visible":true,"name":"","app_id":"above",
                "rect":{"x":50,"y":60,"width":200,"height":100}}],
            "nodes":[
                {"id":1,"pid":10,"visible":true,"focused":true,"name":"Text","app_id":"editor",
                    "rect":{"x":100,"y":0,"width":400,"height":300},
                    "window_rect":{"x":2,"y":20,"width":396,"height":278}},
                {"id":2,"pid":20,"visible":false,"name":"","app_id":"hidden",
                    "rect":{"x":0,"y":0,"width":10,"height":10}},
                {"id":4,"pid":40,"visible":true,"name":"","app_id":null,
                    "window_properties":{"class":"Old"},
                    "rect":{"x":500,"y":0,"width":400,"height":300}}]}]}]})")
                                           .object());
    QStringList names;
    for (const auto& window : windows)
        names << window.name;
    check(names.join(' ') == "editor Old above", "Sway shows floating windows on top");
    check(windows[0].rect == QRect(102, 20, 396, 278) && windows[0].surface.scale == 1.5 &&
              windows[0].surface.focused,
          "the frame of a window on Sway is left out");
}
void windowsOnNiri() {
    const auto screens = json(R"([{"id":1,"output":"A","is_active":true,"active_window_id":2},
                                  {"id":2,"output":"A","is_active":false,"active_window_id":4}])");
    const auto outputs =
        json(R"({"A":{"logical":{"x":100,"y":0,"width":1536,"height":864,"scale":1.25}}})").object();
    const auto windows = Niri::visible(json(R"([
        {"id":1,"title":"","app_id":"one","pid":10,"workspace_id":1,"is_focused":false,
            "is_floating":false,"layout":{"tile_pos_in_workspace_view":null}},
        {"id":2,"title":"","app_id":"two","pid":20,"workspace_id":1,"is_focused":false,
            "is_floating":false,"layout":{"tile_pos_in_workspace_view":null}},
        {"id":3,"title":"","app_id":"above","pid":30,"workspace_id":1,"is_focused":true,
            "is_floating":true,"layout":{"tile_pos_in_workspace_view":[10.0,20.0],
                "window_offset_in_tile":[2.0,2.0],"window_size":[300,200]}},
        {"id":4,"title":"","app_id":"away","pid":40,"workspace_id":2,"is_focused":false,
            "is_floating":false,"layout":{"tile_pos_in_workspace_view":null}}])")
                                           .array(),
                                       screens.array(), outputs);
    check(windows.size() == 2 && windows[0].name == "two" && windows[1].name == "above",
          "niri reads the tiled windows of the workspace on screen as one");
    check(windows[0].rect == QRect(100, 0, 1536, 864) && windows[0].others == QStringList{"one", "two"},
          "every application of the workspace is known");
    check(windows[1].rect == QRect(112, 22, 300, 200), "a floating window on niri has its own place");
}
void windowsOnSharedDesktops() {
    const QVector<Shared::Monitor> monitors{{"A", {0, 0, 1536, 864}, 1.25}, {"B", {1536, 0, 800, 600}}};
    auto windows = Shared::visible({{.id = "1", .name = "one", .outputs = {"A"}, .focused = true},
                                    {.id = "2", .name = "two", .outputs = {"A"}, .used = 5},
                                    {.id = "3", .name = "gone", .outputs = {"A"}, .shown = false},
                                    {.id = "4", .name = "far", .outputs = {"B"}}},
                                   monitors);
    check(windows.size() == 2 && windows[1].name == "one" && windows[1].surface.focused &&
              windows[1].rect == monitors[0].area && windows[0].name == "far",
          "windows without a known place are read as one for each screen");
    check(windows[1].others == QStringList{"two", "one"}, "every application on the screen is known");
    windows = Shared::visible(
        {{.id = "1", .name = "front", .outputs = {"B"}, .place = {10, 20, 300, 200}, .used = 9},
         {.id = "2", .name = "secret", .outputs = {"B"}, .place = {200, 100, 300, 200}},
         {.id = "3", .name = "alone", .outputs = {"B"}, .place = {600, 0, 100, 50}}},
        monitors);
    check(windows.size() == 3 && windows[2].name == "front" &&
              windows[2].rect == QRect(1546, 20, 300, 200),
          "a window on COSMIC has its own place, and the one used last is on top");
    check(windows[2].others == QStringList{"secret"} && windows[1].others.isEmpty(),
          "a window that touches another one counts for it");
    for (bool reversed : {false, true}) {
        QVector<Shared::Toplevel> mixed{
            {.id = "1", .name = "private", .outputs = {"A"}},
            {.id = "2", .name = "public", .outputs = {"A"}, .used = 1},
            {.id = "3", .name = "editor", .outputs = {"A"}, .place = {50, 50, 200, 80}}};
        if (reversed)
            std::reverse(mixed.begin(), mixed.end());
        windows = Shared::visible(mixed, monitors);
        check(windows.size() == 2 && windows.last().name == "editor" &&
                  windows.last().others.contains("private") && windows.last().others.contains("public"),
              "overlapping grouped windows keep every identity for exclusion");
    }
    check(Shared::allows("(\n    keyboard: Modifiers,\n    pointer: false,\n)") &&
              !Shared::allows("(keyboard: None, pointer: true)") && !Shared::allows(""),
          "the setting of COSMIC for the modifier keys");
}
#endif
int main(int argc, char** argv) {
    Q_INIT_RESOURCE(defaults);
    QApplication app(argc, argv);
#ifdef Q_OS_LINUX
    windowsOnHyprland();
    windowsOnSway();
    windowsOnNiri();
    windowsOnSharedDesktops();
#endif
    QString err;
    {
        const auto legacy = parseConfig("[widget]\nwidth = 360\n", err);
        check(legacy && legacy->style == Style{} && legacy->style.details.needsPassage() &&
                  !legacy->style.compact.needsEntry(),
              "existing cards keep their layouts");
        for (const auto* value : {"", "source,", "word,unknown", "word, word"})
            check(!parseConfig(QString("[widget]\ncompact = ") + value, err),
                  "reject empty, unknown and repeated card fields");
        QJsonObject latest{{"tag_name", "v1.10.0"},
                           {"draft", false},
                           {"prerelease", false},
                           {"assets", QJsonArray{QJsonObject{{"name", "../unknown"}}}}};
        const auto release = Release::read(latest);
        check(release && release->newerThan("1.9.9") && !release->newerThan("1.10.0") &&
                  !release->newerThan("2.0.0") &&
                  release->url() == QUrl("https://github.com/clover1417/glim/releases/tag/v1.10.0"),
              "compare stable releases numerically and ignore unknown download targets");
        for (const auto* key : {"draft", "prerelease"}) {
            latest[key] = true;
            check(!Release::read(latest), "ignore unpublished builds");
            latest[key] = false;
        }
        for (const auto* tag : {"1.0.0", "v2.0", "v2.0.1-rc1", "v1.2.3/evil", "v99999999999.1.1"}) {
            latest["tag_name"] = tag;
            check(!Release::read(latest), "update tags must match the release format");
        }
    }
    auto source = templateText();
    check(!source.isEmpty(), "configuration resources");
    auto cfg = parseConfig(source, err);
    check(cfg && cfg->online && !cfg->unassigned && !cfg->standard.prefetch &&
              std::none_of(cfg->apps.begin(), cfg->apps.end(), [](const auto& p) { return p.enabled; }),
          "the shipped settings only add applications to leave them alone");
    check(!cfg->profile("BITWARDEN").enabled && !cfg->profile("org.kde.kwalletmanager").enabled &&
              cfg->profile("firefox").enabled && cfg->profile("firefox").delay == 150 &&
              cfg->profile("any-program").automatic(),
          "password managers are off by default and names ignore case");
    auto legacy = parseConfig("[default]\nhold=Alt+Q\n[app:BITWARDEN]\nmode=game", err);
    check(legacy && legacy->online && !legacy->profile("bitwarden").enabled &&
              !legacy->profile("org.keepassxc.KeePassXC").enabled &&
              legacy->profile("KeePass").hold == "Alt+Q" && legacy->profile("writer").enabled,
          "older files inherit all password manager exclusions, including partially configured apps");
    check(!parseConfig("[app:Writer]\nmode=game\n[app:writer]\nenabled=false", err),
          "app IDs are unambiguous across case variants");
    check(!parseConfig(source + "\n[app:*]\nhold = Ctrl+Alt", err), "no wildcard");
    check(!parseConfig(source + "\n[app:Demo]\nhold = Q", err), "unsupported modifier");
    check(!parseConfig("[widget]\naccent=#182029", err), "contrast");
    check(!parseConfig("[app:Demo]\ninterval_ms=0", err), "no busy polling");
    check(!parseConfig("[default]\nprefetch=true", err), "reading ahead needs an explicit app");
    check(!parseConfig("[app:Glim]\nenabled=true", err) &&
              eligibleApps({"Glim", "glim", "App", "app", "", "a/b"}).size() == 1,
          "only eligible app identifiers can have profiles");
    auto opt = parseConfig("[app:Media]\nmode=game\nprefetch=true\ninterval_ms=500", err);
    check(opt && opt->profile("media").game() && opt->profile("media").prefetch &&
              opt->profile("MEDIA").interval == 500 && !opt->profile("other").prefetch,
          "reading ahead stays confined to the opted-in app");
    const auto oldSource =
        QStringLiteral("[general]\nonline=false\n[silver]\nhold=Alt+K\nprefetch=true");
    const auto legacyProfile = parseConfig(oldSource, err);
    check(legacyProfile && legacyProfile->unassigned && !legacyProfile->unassigned->prefetch &&
              legacyProfile->profile("silver") == legacyProfile->standard &&
              legacyProfile->unassigned->hold == "Alt+K",
          "legacy preferences have no implicit app binding");
    if (legacyProfile && legacyProfile->unassigned) {
        const auto transferred =
            parseConfig(assignProfile(oldSource, "Studio", *legacyProfile->unassigned), err);
        check(transferred && !transferred->online && !transferred->unassigned &&
                  transferred->profile("studio") == *legacyProfile->unassigned,
              "explicit transfer preserves shortcuts and offline mode without enabling prefetch");
    }
    auto updated = replaceFields(source + "\n[app:Demo]\nhold = Ctrl+Alt\n",
                                 {{"widget/scale", "1.25"}, {"app:Second/hold", "Alt+Shift"}});
    cfg = parseConfig(updated, err);
    check(cfg && cfg->style.scale == 1.25 && !cfg->apps["Demo"].right &&
              cfg->profile("Second").hold == "Alt+Shift" && cfg->profile("Demo").hold == "Ctrl+Alt",
          "profile independence");
    check(updated.contains("# All other apps"), "comments preserved");
    auto custom = replaceFields(source, {{"app:firefox/hold", "Ctrl+Shift+K"},
                                         {"app:firefox/expand", "P"},
                                         {"app:firefox/mode", "document"},
                                         {"app:Editor/enabled", "false"}});
    cfg = parseConfig(custom, err);
    check(cfg && cfg->native && cfg->standard.delay == 150 && cfg->standard.hold == "Alt" &&
              cfg->standard.screenshot == "F8" && cfg->standard.expand == "F6" &&
              !cfg->standard.right && cfg->standard.enabled &&
              cfg->apps["firefox"].mode == "document" && triggerOf(cfg->apps["firefox"].hold) == "K" &&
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
    check(!parseConfig("[app:Demo]\nexpand=F8\nscreenshot=F8", err), "screenshot shortcut collision");
    auto oldKeys = parseConfig(
        "[silver]\nexpand=F8\n[default]\nscreenshot=F10\n[app:Browser]\nmode=document", err);
    check(oldKeys && oldKeys->unassigned && oldKeys->unassigned->expand == "F8" &&
              oldKeys->unassigned->screenshot != "F8" && oldKeys->apps["Browser"].screenshot == "F10",
          "retain old shortcuts and inherit screenshot keys");
    auto legacyKeys = parseConfig("[default]\nexpand=F8\n[app:Writer]\nexpand=F7", err);
    check(legacyKeys && legacyKeys->profile("Writer").screenshot == legacyKeys->standard.screenshot,
          "an app inherits the resolved screenshot key after a shortcut upgrade");
    check(!parseConfig("[app:bad/key]\nhold=Alt", err), "malformed app ID");
    check(!parseConfig("[general]\nhold=Alt", err), "unknown general key");
    const auto localOnly = parseConfig("[general]\nonline=false", err);
    check(localOnly && !localOnly->online && localOnly->native, "disable the translation service");
    check(!parseConfig("[general]\nonline=maybe", err), "online requires a boolean");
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
        {
            QSettings state(dir.filePath("updates.ini"), QSettings::IniFormat);
            state.setValue("automatic", "off");
            state.setValue("checked", QDateTime::currentSecsSinceEpoch() - 7200);
            state.setValue("latest", "999.0.0");
            state.sync();
            Updates updates;
            check(!updates.automatic() && !updates.reminder() && !updates.checking(),
                  "daily network access starts off");
            updates.setAutomatic(true);
            check(updates.reminder() && !updates.checking(), "reuse the last check for a day");
            updates.dismiss();
            Updates reopened;
            check(reopened.automatic() && !reopened.reminder() && !reopened.available().isEmpty(),
                  "dismissal survives restart and keeps the update button");
            state.setValue("latest", "999.0.1");
            state.sync();
            check(Updates{}.reminder(), "a new release gets its own reminder");
            state.setValue("latest", "0.0.1");
            state.setValue("checked", QDateTime::currentSecsSinceEpoch() - 90000);
            state.sync();
            check(!Updates{}.status().contains("up to date"), "expired checks do not claim freshness");
        }
        QFile overrideFile(dir.filePath("terminology.conf"));
        check(overrideFile.open(QIODevice::WriteOnly | QIODevice::NewOnly), "new override file");
        overrideFile.write("[game]\nABC = test term | thuật ngữ thử nghiệm\nDMG = -\n");
        overrideFile.close();
        auto custom = line("ABC");
        check(Terminology(custom).body == "<a i=0>ABC</a>", "document ignores game terms");
        custom.game = true;
        check(Terminology(custom).body == "<a i=0>test term</a>" &&
                  Terminology(acronym).body == "his <a i=1>DMG</a>",
              "override or disable terminology without code changes");
        if (original.isNull())
            qunsetenv("XDG_CONFIG_HOME");
        else
            qputenv("XDG_CONFIG_HOME", original);
    }
    check(normal.body == "his <a i=1>DMG</a>" && gaming.body == "his <a i=1>damage</a>" &&
              documentKey != Terminology::cacheKey(acronym),
          "domain isolation");
    check(gaming.keys == QStringList{"his", "damage", "his damage"}, "one request per distinct term");
    auto combat =
        Translation::parse(acronym, QJsonArray{"<a i=1>thiệt hại</a> của anh ấy", "của anh ấy",
                                               "thiệt hại", "thiệt hại của anh ấy"});
    check(combat.glosses.size() == 2 && combat.glosses.last().contextual == "sát thương" &&
              combat.glosses.last().usage == "sát thương của anh ấy" &&
              combat.glosses.last().expansion == "damage" &&
              combat.glosses.last().phrase == "his DMG" && combat.glosses.last().focus == 4 &&
              combat.glosses.last().length == 3,
          "use domain sense with the verbatim acronym and English expansion");
    check(Terminology(line("Open the .dmg file.")).body ==
              "<a i=0>Open</a> the <a i=2>.dmg</a> <a i=3>file</a>.",
          "document file extension");
    auto instruction = phrases(line("Reconstruct the scene with Cognito"));
    check(instruction[0].text == "Reconstruct the scene" &&
              instruction[1].text == instruction[0].text &&
              instruction[2].text == instruction[0].text && instruction[3].text == "with Cognito",
          "imperative and complete object");
    auto action = line("Reconstruct the scene");
    auto scene = read(action, "<a i=0>Xây dựng lại</a> <a i=2>hiện trường</a>",
                      {{"reconstruct", "tái tạo"}, {"scene", "bối cảnh"}});
    check(scene.glosses[2].contextual == "hiện trường" && scene.glosses[2].original == "bối cảnh" &&
              scene.glosses[0].contextual == "Xây dựng lại" &&
              scene.glosses[0].usage == "Xây dựng lại hiện trường",
          "the marked meaning wins over the standalone one");
    auto multi = line("ATK and HP.");
    multi.game = true;
    check(Terminology(multi).body == "<a i=0>attack</a> and <a i=2>health points</a>.",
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
    const auto when = phrases(line("She deposited cash at the bank yesterday."));
    check(when[5].text == "the bank" && when[5].note.isEmpty() && when[6].part == "adv",
          "a day after a noun is no part of its phrase");
    check(phrases(line("We read about the bank tomorrow night."))[6].text.endsWith("tomorrow night"),
          "a day before a noun still belongs to it");
    auto buildPhrase = phrases(line("They build resistance to infection."))[1];
    check(buildPhrase.part == "v" &&
              localEntry("build", buildPhrase.part).original.startsWith("xây dựng"),
          "prefer the local verb sense when build is a verb");
    for (const auto& word :
         QStringLiteral("that what because don't can't it's they're we'll").split(' '))
        check(knownWord(word), "function words and contractions are not misreadings");
    check(!knownWord("thaf") && !knownWord("bookkeeplng"), "misread words stay suspicious");
    check(dictionaryReady() && localEntry("laboratories").original == "phòng thí nghiệm" &&
              localEntry("unpacked").original.contains("hành lý") &&
              localEntry("watertight").original == "kín nước",
          "local standalone senses include inflections");
    check(Rendering::read("a <a i=1>b</a> , c .").text == "a b, c.",
          "marks leave no stray spaces in the sentence");
    const auto b = line("We sat on the bank of the river.");
    Translation offline;
    offline.setOnline(false);
    Gloss g;
    offline.translate(b, [&](const Page& page) { g = page.glosses.value(4); });
    check(offline.size() == 1, "a completed local translation enters the page cache");
    offline.invalidatePages();
    check(offline.size() == 0, "changed terminology invalidates cached local translations");
    Block joined;
    joined.append("Go -", {});
    joined.append("home", {});
    auto splitTokens = line("Go - home");
    offline.translate(joined, [](const Page&) {});
    offline.translate(splitTokens, [](const Page& page) {
        check(page.glosses.size() == 3 && page.glosses.last().word == "home",
              "equal text with different token boundaries retains the hovered meaning");
    });
    check(!offline.requests && g.contextual == "bờ" && g.original == "ngân hàng" &&
              g.usage == "bờ sông" && g.phrase == "the bank of the river" &&
              g.before + g.word + g.after == b.text && g.phrase.mid(g.focus, g.length) == "bank",
          "the river card comes from the offline model");
    check(toJson(sample()) == toJson({g, explain(g)}) &&
              sample().entry.meaning == "sloping land by water",
          "the sample includes the selected sense and its explanation");
    const auto office = line("Well, my office is, and it's already unpacked and prepared. I should "
                             "head back and start the analysis right away.");
    const auto unpack =
        read(office,
             "<a i=0>Vâng</a> , <a i=2>văn phòng</a> của tôi đã <a i=7>sẵn sàng</a> và <a i=6>đã</a> "
             "<a i=9>được chuẩn bị sẵn sàng</a> . Tôi nên <a i=12>quay</a> <a i=13>lại</a> và <a "
             "i=15>bắt đầu</a> <a i=17>phân tích</a> <a i=18>ngay lập</a> <a i=19>tức</a> .",
             {{"unpacked", "giải nén"}, {"head", "cái đầu"}});
    const auto moved = unpack.glosses[7];
    check(moved.contextual == "sẵn sàng" && moved.original == "giải nén" &&
              moved.phrase == "already unpacked",
          "office sense wins over the isolated digital sense");
    check(unpack.glosses[12].contextual == "quay lại" && unpack.glosses[13].contextual == "quay lại" &&
              unpack.glosses[13].phrase == "head back" &&
              unpack.glosses[18].contextual == "ngay lập tức" &&
              unpack.glosses[19].contextual == "ngay lập tức",
          "the words of an expression share its meaning");
    for (const auto& item : unpack.glosses)
        check(!item.contextual.contains("văn phòng của tôi đã") &&
                  !item.contextual.contains("Tôi nên quay lại"),
              "no sentence as a word gloss");
    const auto push = read(line("add your key before you push the branch."),
                           "<a i=0>thêm</a> <a i=2>khóa</a> <a i=3>trước khi</a> bạn <a "
                           "i=5>đẩy</a> <a i=7>nhánh</a> .",
                           {{"your", "của bạn"}});
    check(push.glosses[1].contextual == "của bạn" && push.glosses[4].contextual == "bạn",
          "a word that the translation left out takes no place from another one");
    const auto stand = read(line("lift your desktop slowly"),
                            "<a i=3>từ từ</a> nhấc <a i=2>máy tính để bàn của</a> bạn",
                            {{"desktop", "máy tính để bàn"}});
    check(stand.glosses[1].contextual == "của bạn" && stand.glosses[2].contextual == "máy tính để bàn",
          "a small word takes back the part that its neighbour swallowed");
    auto clinic = line("It must be identified on a proper laboratory table. Alas, this humble clinic "
                       "of mine is not furnished for this task.");
    auto doctor = read(clinic,
                       "Nó phải được <a i=3>xác định</a> trên một <a i=8>bàn</a> <a i=7>thí nghiệm</a> "
                       "<a i=6>thích hợp</a> . <a i=9>Than ôi</a> , <a i=12>phòng khám</a> <a "
                       "i=11>khiêm tốn</a> này của <a i=14>tôi</a> không <a i=17>được trang bị</a> cho "
                       "<a i=20>nhiệm vụ</a> này.",
                       {{"this", "cái này"}, {"laboratory", "phòng thí nghiệm"}});
    const auto lab = doctor.glosses[7], humble = doctor.glosses[11], that = doctor.glosses[19];
    check(lab.contextual == "thí nghiệm" && lab.usage == "một bàn thí nghiệm thích hợp" &&
              lab.phrase.mid(lab.focus, lab.length) == "laboratory table" && !lab.note.isEmpty(),
          "noun compound in a reordered phrase");
    check(humble.usage == "phòng khám khiêm tốn" && humble.phrase == "humble clinic" &&
              humble.phrase.mid(humble.focus, humble.length) == "humble",
          "adjective with noun");
    check(that.contextual == "này" && that.usage == "nhiệm vụ này" && that.phrase == "this task" &&
              that.phrase.mid(that.focus, that.length) == "this" && doctor.glosses[20].focus == 5 &&
              doctor.glosses[10].phrase != that.phrase,
          "repeated determiners and exact hovered position");
    check(doctor.glosses[9].sentence.startsWith("Than ôi, phòng khám") &&
              doctor.glosses[0].sentence.endsWith("thích hợp."),
          "each word keeps its own sentence");
    auto silent = read(office, "Bản dịch không đánh dấu từ nào cả.", {{"unpacked", "giải nén"}});
    check(silent.glosses[7].contextual == "giải nén" && silent.glosses[7].usage.isEmpty() &&
              read(office, "Bản dịch không đánh dấu từ nào cả.").glosses[7].contextual.isEmpty(),
          "an answer without marks falls back to the standalone meaning");
    auto tears =
        read(line("She broke the news to him gently, but he burst into tears anyway."),
             "Cô <a i=6>nhẹ</a> <a i=1>nhàng</a> <a i=3>báo tin</a> cho anh, <a i=12>nhưng anh "
             "vẫn</a> <a i=11>bật</a> <a i=9>khóc</a> <a i=10>.</a>");
    check(tears.glosses[6].contextual == "nhẹ nhàng" && tears.glosses[1].contextual.isEmpty() &&
              tears.glosses[7].contextual == "nhưng" && tears.glosses[8].contextual == "anh" &&
              tears.glosses[12].contextual == "vẫn",
          "a known sense takes back what the marks gave to its neighbours");
    auto strike = read(line("Hold the button to charge a heavy strike that ignores enemy defense."),
                       "<a i=0>Giữ</a> <a i=2>nút</a> để <a i=4>tấn</a> <a i=7>công</a> <a i=6>mạnh "
                       "mẽ</a> , <a i=9>bỏ qua</a> <a i=11>phòng thủ</a> <a i=10>của kẻ thù</a> .");
    check(strike.glosses[4].contextual == "tấn công" && strike.glosses[2].contextual == "nút",
          "a compound split between two words stays whole");
    auto build = read(line("If the build fails, remove the stale cache directory."),
                      "Nếu quá <a i=2>trình xây dựng</a> <a i=3>không thành công</a> , <a i=4>hãy "
                      "xóa</a> <a i=8>thư mục</a> <a i=7>bộ đệm</a> <a i=6>cũ</a> .");
    check(build.glosses[2].contextual == "quá trình xây dựng" &&
              build.glosses[6].usage == "thư mục bộ đệm cũ",
          "a mark that starts inside a compound grows to its beginning");
    auto bank = line("The bank closed. The river bank eroded.");
    auto senses = read(bank, "<a i=1>Ngân hàng</a> <a i=2>đóng cửa</a> . <a i=5>Bờ</a> <a i=4>sông</a> "
                             "<a i=6>bị xói lở</a> .");
    check(senses.glosses[1].contextual == "ngân hàng" && senses.glosses[5].contextual == "bờ",
          "repeated surface form");
    const auto contract = line("The contract is watertight.");
    QJsonArray marked{"Hợp đồng <a i=3>kín nước</a>."};
    for (const auto& key : Terminology(contract).keys)
        marked << localEntry(key).original;
    check(Translation::parse(contract, marked).glosses.value(3).contextual == "chặt chẽ",
          "a marked literal service answer can use an explicit dictionary example");
    marked[0] = "Hợp đồng <a i=3>hoàn hảo</a>.";
    check(Translation::parse(contract, marked).glosses.value(3).contextual == "hoàn hảo",
          "preserve a nonliteral service answer");
    auto test = line("I have faith in your judgement.");
    QJsonArray data{"Tôi có <a i=2>niềm tin</a> vào <a i=5>sự phán xét</a> của bạn."};
    for (const auto& key : Terminology(test).keys)
        data << (key == "faith" ? "đức tin" : key == "in" ? "TRONG" : "nghĩa riêng");
    auto faith = Translation::parse(test, data).glosses[2];
    check(faith.contextual == "niềm tin" && faith.original == "đức tin" &&
              Translation::parse(test, data).glosses[3].original == "trong",
          "sentence and standalone meanings come from one answer");
    check(Translation::parse(test, {}).glosses.empty(), "bad network payload");
    check(Translation::parse(test, QJsonArray{"Tôi có niềm tin."}).glosses.empty(),
          "reject an answer with missing parts");
    auto literal = line("He typed \"a < b\" & left.");
    const auto escaped = Terminology(literal).body;
    check(escaped.contains("&lt;") && escaped.contains("&amp;") &&
              Rendering::read("Anh ấy gõ &quot; <a i=2>a</a> &lt; b &quot; &amp; rời đi .").text ==
                  "Anh ấy gõ \"a < b\" & rời đi.",
          "screen text cannot turn into markup");
    check(test.indexAt(test.words[2].box.center()) == 2 && test.indexAt({-20, -20}) < 0, "hit-testing");
    Reader reader;
    check(reader.available(), "Tesseract model");
    readingOrder(reader);
    movingHighlight();
    wrappedParagraph(reader);
    paragraphEdges(reader);
    verticalStrokes(reader, offline);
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
    auto noisy = reader.read({pic, {}, QPoint(pointerX, 82)});
    check(noisy.indexAt({pointerX, 82}) >= 0 &&
              (noisy.quality < reliableTextQuality || !noisy.text.contains("Reagpstruct")),
          "over a moving picture, a suspect leading token needs confirmation");
    auto flat = reader.read({pic, {}, QPoint(pointerX, 82), false, true});
    check(flat.quality >= reliableTextQuality &&
              flat.words.value(flat.indexAt({pointerX, 82})).text == "scene",
          "on a page, an unfamiliar neighbour does not hold up a clear word");
    QImage files(900, 300, QImage::Format_RGB32);
    files.fill(Qt::white);
    QPainter folders(&files);
    folders.setRenderHint(QPainter::Antialiasing);
    folders.setFont(font);
    const QStringList names{"accounts", "applications", "defaults", "discord"};
    for (int i = 0; i < names.size(); ++i) {
        const QRect icon(80 + 210 * i, 60, 88, 70);
        folders.fillRect(icon.adjusted(0, -12, -50, 0), QColor("#29749c"));
        folders.fillRect(icon, QColor("#3daee9"));
        folders.setPen(QPen(QColor("#1d5a7a"), 4));
        folders.drawEllipse(icon.center(), 16, 16);
        folders.drawLine(icon.center() - QPoint(0, 10), icon.center() + QPoint(0, 10));
        folders.setPen(QColor("#232629"));
        folders.drawText(QRect(icon.left() - 60, 140, 208, 40), Qt::AlignCenter, names[i]);
    }
    folders.end();
    for (int i = 0; i < names.size(); ++i) {
        const QPoint icon(124 + 210 * i, 95), label(124 + 210 * i, 160);
        check(reader.read({files, {}, icon, false, true, true}).indexAt(icon) < 0,
              "an icon is not a word");
        const auto text = reader.read({files, {}, label, false, true, true});
        check(text.words.value(text.indexAt(label)).text == names[i], "the name below an icon");
    }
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
    {
        const auto custom = parseConfig("[widget]\ncompact = translation, source, definition\n"
                                        "details = word,meaning\n",
                                        err);
        check(custom && custom->style.compact.needsEntry() && custom->style.compact.needsPassage() &&
                  custom->style.compact.text() == "translation,source,definition",
              "quick lookup can include the passage and dictionary");
        const auto& style = custom->style;
        auto record = sample();
        check(Card::description(style, record, false) ==
                      record.gloss.sentence + ". " + b.text + ". " + record.entry.meaning &&
                  Card::description(style, record, true) == g.word + ". " + g.contextual,
              "only the selected fields appear in the requested order");
        const auto details = Card::render(style, record.gloss, true, record.entry);
        record.gloss.sentence.clear();
        record.entry.meaning.clear();
        check(Card::render(style, record.gloss, true, record.entry) == details,
              "unselected fields have no effect on the painted card");
        auto reversed = style;
        std::reverse(reversed.details.fields.begin(), reversed.details.fields.end());
        check(Card::render(reversed, record.gloss, true, record.entry) != details,
              "a reordered layout changes the painted card");
        auto single = style;
        single.compact.fields = {CardField::Translation};
        record.gloss = {};
        record.gloss.sentence = record.gloss.contextual = "same";
        check(Card::description(single, record, false) == record.gloss.sentence,
              "a hidden headline cannot suppress the only selected field");
        single.compact.fields = {CardField::Alternatives};
        record.gloss.original = record.entry.alternatives = "alternate";
        check(Card::description(single, record, false) == record.entry.alternatives,
              "a hidden literal cannot suppress other meanings");
    }
    {
        auto checkLabel = [&](const QString& word, const QString& inferred, const QString& type,
                              const QString& expected) {
            Gloss selected;
            selected.word = word;
            selected.part = inferred;
            Definition entry;
            entry.type = type;
            const auto actual = Card::render(Style{}, selected, true, entry, 1.25);
            selected.part.clear();
            entry.type.clear();
            entry.head = word + QChar::Nbsp + expected;
            check(actual == Card::render(Style{}, selected, true, entry, 1.25),
                  "expanded word has a parenthesized part of speech");
        };
        checkLabel("bank", "n", "n", "(n)");
        checkLabel("they", "pron", {}, "(pron)");
        checkLabel("light", "adj", "n", "(n)");
        checkLabel("open", {}, "v", "(v)");
        checkLabel("them", "pron", "pronoun", "(pron)");
        checkLabel("we", "pron", "đại từ", "(pron)");
        checkLabel("bridge", {}, "noun", "(n)");
        checkLabel("heavy", "adj", "adjective", "(adj)");
        checkLabel("again", "adv", "(adv)", "(adv)");
        const auto sentence = interpret(line("They crossed the river."), {}, {});
        const auto& subject = sentence.glosses.front();
        check(partLabel(subject, explain(subject)) == "(pron)",
              "pronouns keep their label when there is no local definition");
    }
    check(face.width() <= 360 && big.height() > face.height(), "card sizing");
    check(face == Card::render(Style{}, sample().gloss, false),
          "settings preview matches the game card");
    {
        Style style;
        style.background = QColor("#757575");
        style.foreground = style.muted = Qt::white;
        style.accent = Qt::black;
        auto draft = g;
        draft.draft = true;
        check(Card::render(style, draft, false) == Card::render(style, g, false) &&
                  Card::render(Style{}, draft, false) != face,
              "a low-contrast draft falls back to the validated accent");
    }
    Style narrow;
    narrow.width = 260;
    auto checkPopup = [&](const Style& style, bool expanded) {
        Card popup;
        popup.present(style, g, expanded, {}, QPoint(100, 100));
        for (qreal ratio : {1.0, 1.25, 1.5, 2.0}) {
            const auto expected = Card::render(style, g, expanded, {}, ratio, popup.width());
            QImage actual(popup.size() * ratio, QImage::Format_ARGB32_Premultiplied);
            actual.setDevicePixelRatio(ratio);
            actual.fill(Qt::transparent);
            popup.QWidget::render(&actual);
            if (actual != expected) {
                QImage direct(actual.size(), actual.format());
                direct.setDevicePixelRatio(ratio);
                direct.fill(Qt::transparent);
                QPainter painter(&direct);
                popup.paint(painter);
                painter.end();
                qWarning() << "Qt" << qVersion() << (expanded ? "expanded" : "compact") << "DPR"
                           << ratio << "popup" << actual.size() << "expected" << expected.size()
                           << "direct paint matches" << (direct == expected);
            }
            check(actual == expected, "popup text is rasterized at the destination pixel ratio");
        }
    };
    checkPopup(Style{}, false);
    checkPopup(Style{}, true);
    checkPopup(narrow, true);
    auto shortForm = g;
    shortForm.before = "the ";
    shortForm.after = " of the river";
    check(face == Card::render(Style{}, shortForm, false), "hover uses only the short phrase");
    check(big != Card::render(Style{}, shortForm, true), "expanded card keeps the source clause");
    auto repeated = g;
    repeated.original = g.contextual.toUpper();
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
    auto longPage = read(longBlock, "Cô ấy đi theo con đường ven sông đến cây cầu cũ.");
    for (const auto& item : longPage.glosses)
        check(item.before + item.word + item.after == longBlock.text, "no arbitrary word window");
    auto longGloss = longPage.glosses.first();
    longGloss.contextual = "Cô ấy";
    longGloss.original = "cô ấy";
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
        const auto recent = lookup("humble", "khiêm tốn", "khiêm tốn", "phòng khám khiêm tốn");
        const auto copy = lookupFrom(toJson(recent));
        check(copy.gloss.usage == recent.gloss.usage && copy.gloss.focus == 3 &&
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
    auto video = line("Winter Palace - Multiplayer Mode Trailer \"House of Greed\"");
    const auto titleGloss =
        read(video,
             "<a i=0>Winter</a> <a i=1>Palace</a> - <a i=5>Trailer</a> <a i=4>chế độ</a> <a i=3>nhiều "
             "người chơi</a> &quot; <a i=6>House</a> of <a i=8>Greed</a> &quot;",
             {{"trailer", "xe kéo"}, {"greed", "lòng tham"}, {"house of greed", "ngôi nhà tham lam"}})
            .glosses;
    for (const auto& item : titleGloss)
        check(!item.phrase.contains("Palace - Multiplayer") &&
                  !item.phrase.contains("Trailer \"House") &&
                  item.usage.contains("Winter") == (item.phrase == "Winter Palace") &&
                  !item.contextual.contains("- "),
              "title boundaries prevent a complete headline in a compact gloss");
    const auto trailer = titleGloss[5], greed = titleGloss.last();
    check(trailer.phrase == "Multiplayer Mode Trailer" &&
              trailer.usage == "Trailer chế độ nhiều người chơi" &&
              trailer.phrase.mid(trailer.focus, trailer.length) == "Trailer" &&
              trailer.original == "xe kéo" && greed.phrase == "House of Greed" &&
              greed.phrase.mid(greed.focus, greed.length) == "Greed" &&
              greed.sentence.contains("Winter Palace"),
          "separate title senses; preserve full detail");
    auto quoted = phrases(line("Archive Interview Trailer “Map of Stars”"));
    check(quoted.last().text == "Map of Stars" && quoted[2].text == "Archive Interview Trailer",
          "opening quote starts a new phrase");
    auto shortName = phrases(line("Reader’s choice of books"));
    check(shortName.last().text.contains("choice of books"), "internal possessive is not a boundary");
    auto complex = line("The international medical research laboratory safety committee met.");
    auto chunks = phrases(complex);
    check(chunks[4].text == "The international medical research laboratory safety committee",
          "long noun groups are not cut by a word window");
    auto shifted = g;
    shifted.before = "We sat on the bank of the ";
    shifted.word = "river";
    shifted.after = ".";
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
    auto ink = [](const QImage& image, QColor color) {
        QRect pixels;
        for (int y = 0; y < image.height(); ++y)
            for (int x = 0; x < image.width(); ++x)
                if (image.pixel(x, y) == color.rgba())
                    pixels |= QRect(x, y, 1, 1);
        return pixels;
    };
    auto threeRows = g;
    threeRows.usage.clear();
    threeRows.word = "riverbank";
    threeRows.phrase = "the riverbank";
    threeRows.length = threeRows.word.size();
    for (double scale : {0.75, 1.0, 1.5, 2.0}) {
        Style style;
        style.scale = scale;
        auto img = Card::render(style, threeRows, false, {}, 1.25);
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
        const auto report = read(line("They crossed the river."),
                                 "<a i=0>Họ</a> <a i=1>băng qua</a> <a i=2>con</a> <a i=3>sông</a>.",
                                 {{"they", "họ"}, {"river", "sông"}});
        for (const int i : {0, 3}) {
            const auto& selected = report.glosses.at(i);
            Card::render(Style{}, selected, true, localEntry(wordKey(selected.word), selected.part),
                         1.25)
                .save(QString(argv[1]) + "/" + selected.part + ".png");
        }
        face.save(QString(argv[1]) + "/small.png");
        Card::render(Style{}, lab, false, {}, 1.25).save(QString(argv[1]) + "/lab.png");
        Card::render(Style{}, moved, false, {}, 1.25).save(QString(argv[1]) + "/office.png");
        Card::render(Style{}, g, false, {}, 1.25).save(QString(argv[1]) + "/bank.png");
        Card::render(Style{}, g, true, sample().entry, 1.25).save(QString(argv[1]) + "/expanded.png");
        Card::render(Style{}, faith, false, {}, 1.25).save(QString(argv[1]) + "/faith.png");
        Card::render(narrow, longGloss, false, {}, 1.25).save(QString(argv[1]) + "/wrapped.png");
        Card::render(Style{}, repeated, false, {}, 1.25).save(QString(argv[1]) + "/same.png");
    }
    QTextStream(stdout) << "PASS" << Qt::endl;
}
