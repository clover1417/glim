#include "card.h"
#include "tui/settings.h"
#include "tui/terminal.h"
#include <QCoreApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QJsonArray>
#include <QProcess>
#include <QTextStream>
#include <QtConcurrentRun>
#include <clocale>
#include <utility>

namespace glim::tui {
namespace {
QString str(const QJsonObject& item, const char* key) {
    return item.value(QLatin1String(key)).toString();
}
QString source(const QJsonObject& item) {
    return str(item, "before") + str(item, "word") + str(item, "after");
}
QString meaning(const QJsonObject& item) {
    auto text = str(item, "contextual");
    return text.isEmpty() ? str(item, "original") : text;
}
QString duration(const QJsonObject& state, const char* name) {
    const auto ms = state.value(QLatin1String(name)).toDouble();
    return ms > 0 ? QString::number(qRound(ms)) + " ms" : QStringLiteral("Waiting");
}

enum Tab { Recent, Profiles, Appearance, General };
enum class Prompt { None, Search, App, Value, Remove, Discard, Enable };
const QStringList tabs{"Recent", "Profiles", "Appearance", "General"};

struct View {
    Terminal term;
    Settings settings;
    QJsonObject state;
    QFuture<QJsonObject> request;
    QString action, inFlight;
    QVector<QJsonObject> recent;
    QStringList ids, apps;
    Tab tab = Recent;
    Prompt prompt = Prompt::None;
    int index = 0, offset = 0, page = 1, scroll = 0, maxScroll = 0;
    bool details = false, help = false, replace = false, done = false, exitAfterDiscard = false;
    QString note, filter, input;
    QJsonObject opened;
    QElapsedTimer clock;
    qint64 refreshAt = 0;

    bool on() const {
        return state["enabled"].toBool();
    }
    bool profileOpen() const {
        return tab == Profiles && !settings.section.isEmpty();
    }
    bool blocked() const {
        return !settings.error.isEmpty();
    }
    QString hold() const {
        auto key = str(state, "hold");
        return key.isEmpty() ? settings.config.standard.hold : key;
    }
    void updateRows() {
        const auto previous = recent.value(index);
        const auto query = clean(prompt == Prompt::Search ? input : filter);
        recent.clear();
        for (auto entry : state["recent"].toArray()) {
            const auto item = entry.toObject();
            if (!query.isEmpty()) {
                const auto haystack = source(item) + " " + meaning(item) + " " + str(item, "phrase") +
                                      " " + str(item, "sentence");
                if (!clean(haystack).contains(query, Qt::CaseInsensitive))
                    continue;
            }
            if (tab == Recent && (index > 0 || details) && item == previous)
                index = recent.size();
            recent.append(item);
        }
        ids = profiles(settings.config);
        const int count = tab == Recent                       ? recent.size()
                          : tab == Profiles && !profileOpen() ? ids.size()
                                                              : settings.fields.size();
        index = qBound(0, index, std::max(0, count - 1));
    }
    void reload() {
        settings.load();
        ids = profiles(settings.config);
        if (profileOpen() && !settings.creating && !ids.contains(settings.section))
            settings.open({});
        updateRows();
    }
    void select(Tab next) {
        tab = next;
        prompt = Prompt::None;
        details = false;
        opened = {};
        settings.open(tab == Appearance ? "widget" : tab == General ? "general" : "");
        index = offset = scroll = 0;
        updateRows();
    }
    void pollReader() {
        if (request.isValid() && request.isFinished()) {
            auto response = request.result();
            request = {};
            if (inFlight != "recent") {
                note = str(response, "error");
                if (note.isEmpty() && inFlight == "reload")
                    note =
                        response.value("running").toBool(true) ? "Reader reloaded" : "Settings checked";
                refreshAt = 0;
            } else {
                state = response;
                if (!settings.dirty() && prompt == Prompt::None)
                    reload();
                else
                    updateRows();
                refreshAt = clock.elapsed() + 700;
            }
        }
        if (request.isValid())
            return;
        inFlight.clear();
        if (action.isEmpty() && clock.elapsed() >= refreshAt)
            action = "recent";
        if (!action.isEmpty()) {
            inFlight = std::exchange(action, {});
            request = QtConcurrent::run([verb = inFlight] { return command(verb); });
        }
    }
    void save(bool confirmed = false) {
        if (!confirmed && settings.enablingProtectedApp()) {
            prompt = Prompt::Enable;
            return;
        }
        if (!settings.dirty()) {
            note = "No changes to save";
            return;
        }
        auto id = settings.section;
        if (!settings.apply(settings.candidate(), note))
            return;
        note = "Saved " + (tab == Profiles ? label(id) : tabs[tab]);
        if (tab == Profiles) {
            select(Profiles);
            index = std::max(0, int(ids.indexOf(id)));
        }
        refreshAt = 0;
    }
    void editFile() {
        term.leave();
        QProcess editor;
        editor.setProcessChannelMode(QProcess::ForwardedChannels);
        editor.setInputChannelMode(QProcess::ForwardedInputChannel);
        editor.start(QCoreApplication::applicationFilePath(), {"config", "edit"});
        const bool success = editor.waitForStarted() && editor.waitForFinished(-1) &&
                             editor.exitStatus() == QProcess::NormalExit && !editor.exitCode();
        if (!term.enter()) {
            done = true;
            return;
        }
        reload();
        term.invalidate();
        if (!success)
            note = "Could not edit glim.conf. Check VISUAL or EDITOR.";
        else if (!blocked())
            action = "reload";
    }
    void back() {
        if (details) {
            details = false;
            opened = {};
            scroll = 0;
        } else if (settings.dirty()) {
            exitAfterDiscard = false;
            prompt = Prompt::Discard;
        } else if (profileOpen()) {
            const auto id = settings.section;
            select(Profiles);
            index = std::max(0, int(ids.indexOf(id)));
        } else if (tab != Recent) {
            select(Recent);
        } else if (!filter.isEmpty()) {
            filter.clear();
            index = 0;
            updateRows();
        } else
            done = true;
    }
    void promptKey(QString k) {
        const auto mode = prompt;
        const auto lower = k.toLower();
        if (k == "\033") {
            prompt = Prompt::None;
            if (mode == Prompt::Search)
                updateRows();
            return;
        }
        if (mode == Prompt::Enable) {
            if (lower == "y" || lower == "n")
                prompt = Prompt::None;
            if (lower == "y")
                save(true);
            return;
        }
        if (mode == Prompt::Remove || mode == Prompt::Discard) {
            if (lower == "n")
                prompt = Prompt::None;
            if (lower != "y")
                return;
            prompt = Prompt::None;
            if (mode == Prompt::Discard) {
                done = exitAfterDiscard;
                select(tab);
                reload();
            } else {
                auto id = ids[index];
                if (settings.apply(removeSection(settings.text, id), note))
                    note = excludedByDefault(label(id)) ? "Restored default exclusion for " + label(id)
                                                        : "Removed " + label(id);
                reload();
            }
            return;
        }
        if (mode == Prompt::App && (k == "\033[A" || k == "\033[B") && !apps.isEmpty()) {
            int i = apps.indexOf(input);
            input = apps[(i < 0 ? 0 : i + (k.endsWith('A') ? -1 : 1) + apps.size()) % apps.size()];
            replace = true;
            return;
        }
        if (k == "\r" || k == "\n") {
            auto value = input.trimmed();
            if (mode == Prompt::Search) {
                filter = value;
                index = offset = 0;
                updateRows();
            } else if (mode == Prompt::App) {
                if (!eligibleApp(value) || ids.contains("app:" + value, Qt::CaseInsensitive)) {
                    note = "Enter a new application ID";
                    return;
                }
                settings.open("app:" + value, true);
                index = offset = 0;
            } else {
                if (value.isEmpty()) {
                    note = "Enter a value or press Esc to cancel";
                    return;
                }
                settings.fields[index].value = value;
            }
            prompt = Prompt::None;
            return;
        }
        if (k == "\177" || k == "\b") {
            if (!input.isEmpty())
                input.chop(input.back().isLowSurrogate() ? 2 : 1);
        } else if (k == "\025")
            input.clear();
        else {
            if (k.startsWith("paste:"))
                k.remove(0, 6);
            if (k.isEmpty() || !(k.front().isPrint() || k.front().isHighSurrogate()))
                return;
            if (replace)
                input.clear();
            if (input.size() < 512)
                input += k;
        }
        replace = false;
        if (mode == Prompt::Search) {
            index = offset = 0;
            updateRows();
        }
    }

    void requestExit() {
        if (settings.dirty()) {
            exitAfterDiscard = true;
            prompt = Prompt::Discard;
        } else
            done = true;
    }
    void key(const QString& k) {
        const auto lower = k.toLower();
        const bool enter = k == "\r" || k == "\n";
        if (k == "\003" || k == "\004")
            return requestExit();
        if (k == "\014") {
            term.invalidate();
            return;
        }
        if (width < 34 || lines.size() < 10) {
            if (prompt == Prompt::Discard)
                return promptKey(k);
            if (lower == "q")
                requestExit();
            return;
        }
        if (help) {
            help = false;
            term.invalidate();
            return;
        }
        note.clear();
        if (prompt != Prompt::None)
            return promptKey(k);
        if (k == "?") {
            help = true;
            term.invalidate();
            return;
        }
        if (k == "\033" || (enter && details))
            return back();
        if (lower == "q")
            return requestExit();
        const bool left = k == "\033[D", right = k == "\033[C";
        const bool up = k == "\033[A" || lower == "k", down = k == "\033[B" || lower == "j";
        const bool home = k == "\033[H" || k == "\033[1~" || k == "g";
        const bool end = k == "\033[F" || k == "\033[4~" || k == "G";
        if (up || down || k == "\033[5~" || k == "\033[6~" || home || end) {
            auto& cursor = details ? scroll : index;
            const int delta = up ? -1 : down ? 1 : k == "\033[5~" ? -page : page;
            cursor = home ? 0 : end ? 1000000 : cursor + delta;
            if (details)
                scroll = qBound(0, scroll, maxScroll);
            else
                updateRows();
            return;
        }
        if (details && (left || right) && !recent.isEmpty()) {
            index = qBound(0, index + (left ? -1 : 1), int(recent.size()) - 1);
            opened = recent[index];
            scroll = 0;
            return;
        }
        if (!settings.fields.isEmpty()) {
            auto& f = settings.fields[index];
            if (left || right || (enter && !f.spec.choices.isEmpty())) {
                f.cycle(left ? -1 : 1);
                return;
            }
            if (enter) {
                prompt = Prompt::Value;
                input = f.value;
                replace = true;
                return;
            }
            if (lower == "s" || k == "\023")
                return save();
        }
        if (k == " " || lower == "p") {
            if (!on() && blocked())
                note = settings.error;
            else if (state.contains("enabled") && action.isEmpty() &&
                     (inFlight.isEmpty() || inFlight == "recent"))
                action = on() ? "off" : "on";
            return;
        }
        if (settings.dirty()) {
            note = "Save with S or discard with Esc before leaving";
            return;
        }
        if (k == "\t" || k == "\033[Z" || (left || right)) {
            select(Tab((tab + (k == "\033[Z" || left ? tabs.size() - 1 : 1)) % tabs.size()));
        } else if (lower == "e") {
            editFile();
        } else if (lower == "r") {
            reload();
            if (!blocked())
                action = "reload";
        } else if (lower == "w")
            select(Appearance);
        else if (lower == "v")
            select(General);
        else if (lower == "a" && !blocked()) {
            select(Profiles);
            apps = applications();
            apps.removeIf([&](auto& app) { return ids.contains("app:" + app, Qt::CaseInsensitive); });
            input = apps.value(0);
            replace = true;
            prompt = Prompt::App;
        } else if (tab == Profiles && !profileOpen() && !blocked()) {
            if (lower == "d" && ids[index].startsWith("app:")) {
                if (settings.config.inheritedApps.contains(ids[index].mid(4)))
                    note = "Excluded by default. Press Enter to change this profile.";
                else
                    prompt = Prompt::Remove;
            } else if (enter) {
                settings.open(ids[index]);
                index = offset = 0;
            }
        } else if (tab == Recent && !details) {
            if (k == "/") {
                input = filter;
                replace = true;
                prompt = Prompt::Search;
            } else if (enter && !recent.isEmpty()) {
                details = true;
                opened = recent[index];
                scroll = 0;
            }
        }
    }

    void status(Line& line, bool compact) const {
        if (compact) {
            line.put("Glim", Accent, 6, true);
        }
        auto color = on() ? Accent : Highlight;
        line.put("●", color, 3);
        if (line.left >= 44)
            line.put("Reader", Primary, 7);
        const bool stopped = !state.value("running").toBool(true);
        auto status = on() ? "ON" : stopped ? "OFF" : state.contains("enabled") ? "PAUSED" : "…";
        line.put(status, color, -1, true);
        line.space(3);
        if (on()) {
            auto app = str(state, "app");
            line.put(fit(app.isEmpty() ? "Waiting for a window" : clean(app), qMin(30, line.left / 2)),
                     Primary);
            if (!app.isEmpty() && line.left > 39) {
                line.space(2);
                line.put("·", Secondary, 3);
                line.put(str(state, "backend"), Secondary);
            }
        }
        QStringList keys{hold()};
        QStringList names{"lookup", "details", "capture"};
        for (const auto* key : {"expand", "screenshot"}) {
            const auto next = str(state, key);
            if (!next.isEmpty())
                keys << next;
        }
        int used = 0;
        for (int i = 0; i < keys.size(); ++i) {
            const int n = cells(keys[i]) + 1 + names[i].size() + (i ? 3 : 0);
            if (used + n + 2 > line.left) {
                keys.resize(i);
                break;
            }
            used += n;
        }
        line.space(line.left - used);
        for (int i = 0; i < keys.size(); ++i) {
            if (i)
                line.space(3);
            line.put(keys[i], Primary, -1, true);
            line.space(1);
            line.put(names[i], Secondary);
        }
    }

    void headings(Line& line) const {
        if (help)
            line.put("Keyboard shortcuts", Highlight, -1, true);
        else if (prompt == Prompt::App)
            line.put("Add application", Highlight, -1, true);
        else if (profileOpen()) {
            line.put("Profiles", Secondary, 10);
            line.put("›", Accent, 3);
            line.put(label(settings.section), Primary, -1, true);
        } else if (details) {
            line.put("Recent", Secondary, 8);
            line.put("›", Accent, 3);
            line.put("Lookup details", Highlight, -1, true);
        } else {
            for (int i = 0; i < tabs.size(); ++i) {
                auto title = tabs[i];
                if (width < 37 && i == Appearance)
                    title = "Card";
                line.put(title, i == tab ? Highlight : Secondary, -1, i == tab);
                if (i + 1 < tabs.size())
                    line.space(2);
            }
        }
        if (settings.dirty())
            line.right("Unsaved", Highlight);
        else if (tab == Recent && !help) {
            const auto count = QString::number(state["lookups"].toInt()) + " lookups";
            const auto cached = QString::number(state["blocks"].toInt()) + " cached";
            if (line.left > count.size() + cached.size() + 3) {
                line.space(line.left - count.size() - cached.size() - 3);
                line.put(count, Secondary);
                line.space(3);
                line.put(cached, Secondary);
            } else
                line.right(count);
        }
    }

    void shortcuts(Line& line) const {
        auto key = [&](QString k, QString name) {
            if (line.left < k.size() + name.size() + 1)
                return;
            line.put(k, Highlight, -1, true);
            line.space(1);
            line.put(name);
            line.space(width >= 70 ? 3 : 2);
        };
        if (help) {
            key("Any key", "back");
        } else if (prompt == Prompt::Enable || prompt == Prompt::Remove || prompt == Prompt::Discard) {
            key("Y", "confirm");
            key("N", "cancel");
        } else if (prompt != Prompt::None) {
            key("Enter", "accept");
            key("Esc", "cancel");
            if (prompt == Prompt::App)
                key("↑↓", "open apps");
            key("Ctrl+U", "clear");
        } else if (details) {
            key("Esc", "back");
            key("↑↓", "scroll");
            key("←→", "previous/next");
            key("Q", "exit");
        } else if (!settings.fields.isEmpty()) {
            key("Enter", "edit");
            key("←→", "change");
            key("S", "save");
            key("Esc", "back");
            key("Tab", "page");
            key("?", "keys");
        } else {
            key("Space", on() ? "pause" : "start");
            key("Tab", "page");
            key("Enter", tab == Recent ? "details" : "edit");
            if (tab == Profiles) {
                key("A", "add");
                key("D", "remove");
            } else
                key("/", "find");
            key("?", "keys");
            key("Q", "exit");
            key("E", "config");
            key("R", "reload");
        }
    }

    void footer(Line& line) const {
        if (prompt == Prompt::Enable) {
            line.put("Enable " + label(settings.section) +
                         (settings.config.online ? " and send text to Google Translate?"
                                                 : " for local lookup?"),
                     Alert, -1, true);
            return;
        }
        if (prompt == Prompt::Discard || prompt == Prompt::Remove) {
            line.put(prompt == Prompt::Discard ? "Discard unsaved changes?"
                                               : "Remove the override for " + label(ids[index]) + "?",
                     Alert, -1, true);
            return;
        }
        if (prompt != Prompt::None) {
            line.put(prompt == Prompt::Search ? "Find"
                     : prompt == Prompt::App  ? "App ID"
                                              : settings.fields[index].spec.label,
                     Accent);
            line.space(2);
            QString value = input;
            while (!value.isEmpty() && cells(value) >= line.left)
                value.remove(0, value.front().isHighSurrogate() ? 2 : 1);
            line.put(value, replace ? Highlight : Primary, -1, true);
            line.put("▏", Accent);
            return;
        }
        if (!note.isEmpty()) {
            line.put(note, Highlight);
            return;
        }
        for (const auto& message : {settings.error, str(state, "error"), readerWarning(state),
                                    str(state, "screenshot_error"), str(state, "notice")})
            if (!message.isEmpty()) {
                line.put(message, Alert);
                return;
            }
        if (tab == Recent && !filter.isEmpty()) {
            line.put("Find: " + filter, Accent);
            line.right("Esc clears the search");
        } else if (!settings.fields.isEmpty() && (width < 60 || tab == Appearance))
            line.put(settings.fields[index].hint(), Secondary);
        else {
            auto path = configPath();
            if (path.startsWith(QDir::homePath() + "/"))
                path.replace(0, QDir::homePath().size(), "~");
            line.put(path, Secondary);
            if (state["first_meaning_ms"].toDouble() > 0)
                line.right("First meaning  " + duration(state, "first_meaning_ms"));
        }
    }

    QVector<Line> lines;
    int width = 0, top = 0, bottom = 0;
    Line& row(int y, bool selected = false) {
        auto& l = lines[y];
        if (selected) {
            l = Line(width + 3, term.colors, true);
            l.space(1);
            l.put("▸", Highlight, 2);
        }
        return l;
    }
    void rule(int y) {
        row(y).put(QString(width, u'─'), Secondary);
    }
    void list(int count, auto paint) {
        page = std::max(1, bottom - top);
        offset = qBound(0, offset, std::max(0, count - page));
        offset = std::max(index - page + 1, std::min(offset, index));
        for (int i = offset; i < count && i - offset < page; ++i)
            paint(row(top + i - offset, i == index), i);
    }
    void showRecent() {
        if (recent.isEmpty()) {
            const auto y = top + (bottom - top) / 3;
            auto& l = row(y);
            if (!filter.isEmpty() || (prompt == Prompt::Search && !input.isEmpty()))
                l.put("No lookups match this search.", Secondary);
            else if (!state.contains("enabled"))
                l.put("Waiting for the reader…", Secondary);
            else if (!on())
                l.put("Press Space to start the reader.", Highlight);
            else {
                l.put("Point at an English word and hold", Primary);
                l.space(1);
                l.put(hold(), Accent, -1, true);
                l.put(".");
                if (y + 2 < bottom)
                    row(y + 2).put("Your recent lookups stay in memory until the reader closes.",
                                   Secondary);
            }
            return;
        }
        if (bottom - top >= 7) {
            bottom -= 3;
            rule(bottom);
            const auto& item = recent[index];
            row(bottom + 1).put("EN", Highlight, 4, true);
            auto& en = row(bottom + 1);
            auto before = clean(str(item, "before"));
            const auto word = clean(str(item, "word"));
            const auto after = clean(str(item, "after"));
            const int room = qMax(0, (en.left - cells(word)) / 2 - 3);
            if (cells(before) > room) {
                before = before.right(room);
                if (before.contains(' '))
                    before = before.section(' ', 1);
                before.prepend(u'…');
            }
            if (!before.isEmpty()) {
                en.put(before);
                en.space(1);
            }
            en.put(word, Highlight, -1, true);
            if (!after.isEmpty() && after.front().isLetterOrNumber())
                en.space(1);
            en.put(after);
            row(bottom + 2).put("VI", Accent, 4, true);
            auto translated = str(item, "sentence");
            if (translated.isEmpty())
                translated = str(item, "usage");
            row(bottom + 2).put(translated.isEmpty() ? meaning(item) : translated);
        }
        const int word = qBound(11, width / 4, 25);
        const int vi = width < 52 ? width - word : qMin(39, width * 36 / 100);
        if (bottom - top >= 4) {
            auto& h = row(top++);
            h.put("English", Secondary, word);
            h.put("Vietnamese", Secondary, vi);
            h.put("Phrase", Secondary);
        }
        list(recent.size(), [&](Line& l, int i) {
            const auto& item = recent[i];
            l.put(str(item, "word"), Primary, word - 2, i == index);
            l.space(2);
            l.put(meaning(item), Accent, vi - 2);
            l.space(2);
            auto phrase = str(item, "phrase");
            if (phrase == str(item, "word") || phrase.isEmpty())
                phrase = source(item);
            l.put(phrase, Secondary);
        });
    }

    void showProfiles() {
        const int name = width >= 64 ? width - 46 : width >= 46 ? width - 29 : width - 12;
        if (bottom - top >= 4) {
            auto& h = row(top++);
            h.put("Profile", Secondary, name);
            h.put("Lookup", Secondary, 17);
            h.put("Mode", Secondary, 12);
            h.put("Details", Secondary, 9);
            h.put("Delay", Secondary);
        }
        list(ids.size(), [&](Line& l, int i) {
            const auto p = settings.config.sectionProfile(ids[i]);
            l.put(label(ids[i]), p.enabled ? Primary : Secondary, name - 2, i == index);
            l.space(2);
            if (!p.enabled) {
                l.put(settings.config.inheritedApps.contains(ids[i].mid(4)) ? "Disabled by default"
                                                                            : "Disabled",
                      Alert);
                return;
            }
            l.put(p.hold, Accent, 17);
            l.put(p.mode, Secondary, 12);
            l.put(p.expand, Primary, 9);
            l.put(QString::number(p.delay) + " ms", Secondary);
        });
    }

    void showApps() {
        if (apps.isEmpty()) {
            row(top).put("Type an application ID below.", Secondary);
            return;
        }
        row(top++).put("Choose an open application or type its ID", Secondary);
        const int selected = apps.indexOf(input);
        const int start = std::max(0, selected - (bottom - top) + 1);
        for (int i = start; i < apps.size() && i - start < bottom - top; ++i)
            row(top + i - start, i == selected).put(apps[i], i == selected ? Accent : Primary);
    }

    void preview() {
        auto swatch = [&](const QString& key, QRgb fallback) {
            for (const auto& f : settings.fields)
                if (f.spec.key == key) {
                    QColor c(prompt == Prompt::Value && &f == &settings.fields[index] ? input
                                                                                      : f.value);
                    if (c.isValid())
                        return c.rgb();
                }
            return fallback;
        };
        const auto& palette = settings.config.style;
        const QRgb bg = swatch("background", palette.background.rgb());
        const auto example = recent.isEmpty() ? toJson(sample()) : recent.first();
        const int space = qMin(width - 40, 46);
        auto previewRow = [&](int i, const QString& text, QRgb ink) {
            auto& l = lines[top + i];
            if (l.selected) {
                l.selected = false;
                l.data += "\033[0m";
            }
            l.space(l.left - space);
            if (i == 0)
                l.put(recent.isEmpty() ? "Example card colors" : "Recent card colors", Secondary);
            else {
                if (term.colors)
                    l.data += color(bg, true);
                l.space(2);
                l.swatch(text, ink, space - 4, i == 2);
                l.space(2);
                if (term.colors)
                    l.data += "\033[0m";
            }
        };
        previewRow(0, {}, bg);
        previewRow(1, {}, bg);
        previewRow(2, meaning(example), swatch("accent", palette.accent.rgb()));
        auto additional = str(example, "usage");
        if (additional.isEmpty() || additional == meaning(example)) {
            additional = str(example, "expansion");
            const auto original = str(example, "original");
            if (additional.isEmpty() && !original.isEmpty() && original != meaning(example))
                additional = "Gốc: " + original;
        }
        if (additional.isEmpty())
            additional = str(example, "sentence");
        previewRow(3, additional, swatch("foreground", palette.foreground.rgb()));
        previewRow(4, str(example, "phrase"), swatch("muted", palette.muted.rgb()));
        previewRow(5, {}, bg);
    }

    void showSettings() {
        if (tab == General && bottom - top >= settings.fields.size() + 5) {
            const int first = top + settings.fields.size() - 1;
            rule(first + 1);
            auto metric = [&](int n, const QString& name, QString value) {
                if (first + n < bottom) {
                    row(first + n).put(name, Secondary, 20);
                    row(first + n).put(value);
                }
            };
            metric(2, "Reader", on() ? str(state, "backend") : "Inactive");
            metric(3, "First meaning", duration(state, "first_meaning_ms"));
            metric(4, "Card ready", duration(state, "card_ready_ms"));
            metric(5, "Scans", QString::number(state["scans"].toInteger()));
            metric(6, "Requests", QString::number(state["requests"].toInteger()));
            metric(7, "Screenshots", QString::number(state["screenshots"].toInteger()));
            if (state.contains("dictionary")) {
                metric(8, "Dictionary", state["dictionary"].toBool() ? "Ready" : "Unavailable");
                metric(9, "OCR", state["ocr"].toBool() ? "Ready" : "Unavailable");
            }
        }
        const bool card = tab == Appearance && width >= 64 && bottom - top >= 6 && term.colors;
        list(settings.fields.size(), [&](Line& l, int i) {
            const auto& f = settings.fields[i];
            l.put(f.spec.label, Primary, 18, i == index);
            l.put(f.changed() ? "*" : "", Highlight, 2);
            QString value = f.value;
            if (f.spec.choices.contains("true"))
                value = value == "true" ? "On" : "Off";
            if (f.spec.color() && QColor(value).isValid())
                l.swatch("██", QColor(value).rgb(), 3);
            if (width < 60)
                l.put(value, Accent);
            else {
                l.put(value, Accent, f.spec.color() ? 15 : 18);
                if (!card)
                    l.put(f.hint(), Secondary);
            }
        });
        if (card)
            preview();
    }

    void showDetails() {
        const auto& r = opened;
        QVector<std::pair<QString, QString>> body;
        QStringList seen;
        auto add = [&](QString title, QString s) {
            s = clean(s);
            if (s.isEmpty() || seen.contains(s, Qt::CaseInsensitive))
                return;
            seen.append(s);
            while (!s.isEmpty()) {
                auto part = fit(s, width - 14);
                if (part.size() < s.size() && part.lastIndexOf(' ') > 0)
                    part.truncate(part.lastIndexOf(' '));
                body.append({title, part});
                title.clear();
                s.remove(0, part.size());
                s = s.trimmed();
            }
        };
        add("Word", str(r, "word"));
        add("Meaning", meaning(r));
        add("Phrase", str(r, "phrase"));
        add("Usage", str(r, "usage"));
        add("Expansion", str(r, "expansion"));
        add("About", str(r, "about"));
        add("Other senses", str(r, "others"));
        if (str(r, "expansion").isEmpty()) {
            add("Original", str(r, "original"));
            add("Dictionary", str(r, "base"));
        }
        add("English", source(r));
        add("Vietnamese", str(r, "sentence"));
        add("Note", str(r, "note"));
        if (str(r, "expansion").isEmpty()) {
            if (const auto sound = str(r, "sound"); !sound.isEmpty())
                add("Pronunciation", str(r, "head") + " /" + sound + "/");
            const auto lookup = lookupFrom(r);
            add("Type", partLabel(lookup.gloss, lookup.entry));
            add("Definition", str(r, "meaning"));
            add("Example", str(r, "example"));
            add("Alternatives", str(r, "alternatives"));
        }
        page = bottom - top;
        maxScroll = qMax(0, int(body.size()) - page);
        scroll = qMin(scroll, maxScroll);
        for (int i = scroll; i < body.size() && i - scroll < page; ++i) {
            auto& l = row(top + i - scroll);
            l.put(body[i].first, Secondary, 14);
            l.put(body[i].second, i == 1 ? Accent : Primary, -1, i < 2);
        }
    }

    void showHelp() {
        auto entry = [&](QString key, QString description) {
            if (top >= bottom)
                return;
            auto& l = row(top++);
            l.put(key, Highlight, 17);
            l.put(description);
        };
        entry("Space / P", "Start or pause the reader");
        entry("Tab / Shift+Tab", "Next or previous page");
        entry("↑↓ / J K", "Move through rows");
        entry("Enter", "Open a lookup, profile or setting");
        entry("/", "Find a recent lookup in either language");
        entry("A / D", "Add an app or remove the selected override");
        entry("W / V", "Appearance or general settings");
        entry("←→", "Change a value or browse lookup details");
        entry("S", "Save settings");
        entry("E / R", "Edit glim.conf or reload settings");
        entry("Esc / Q", "Go back or close the view");
    }

    void draw(int frame) {
        const auto size = term.size();
        const int w = size.width(), h = size.height();
        const bool art = term.colors && w >= 60 && h >= (help ? 24 : 20);
        width = w - 6;
        lines.clear();
        for (int i = 0; i < h; ++i) {
            lines.append(Line(w >= 40 ? w - 3 : w, term.colors));
            if (w >= 40)
                lines.back().space(3);
        }
        if (width < 34 || h < 10) {
            if (prompt == Prompt::Discard) {
                footer(row(0));
                if (h >= 2)
                    shortcuts(row(1));
            } else {
                row(0).put(on() ? "Glim  ON" : "Glim  inactive", Accent);
                if (h >= 2)
                    row(1).put("Resize to 40 x 10 or press Q", Secondary);
            }
        } else {
            int y = art ? 6 : 0;
            status(row(y++), !art);
            if (h >= 22)
                ++y;
            headings(row(y++));
            rule(y++);
            top = y;
            bottom = h - (h >= 22 ? 3 : 2);
            if (help)
                showHelp();
            else if (blocked() && tab != Recent)
                row(top).put("Press E to fix glim.conf, then R to reload.", Highlight);
            else if (prompt == Prompt::App)
                showApps();
            else if (details)
                showDetails();
            else if (tab == Recent)
                showRecent();
            else if (tab == Profiles && !profileOpen())
                showProfiles();
            else
                showSettings();
            footer(row(h - 2));
            if (!note.isEmpty() && prompt != Prompt::None)
                row(h - 1).put(note, Alert);
            else
                shortcuts(row(h - 1));
        }
        QVector<QByteArray> rows;
        for (auto& l : lines)
            rows.append(l.data);
        term.draw(size, rows, art, on(), frame);
    }
};
} // namespace
} // namespace glim::tui

namespace glim {
int terminal() {
    using namespace tui;
    if (!Console::attached()) {
        QTextStream(stderr) << "glim tui needs a terminal. Use glim status or glim recent.\n";
        return 1;
    }
    if (!std::setlocale(LC_CTYPE, "C.UTF-8"))
        std::setlocale(LC_CTYPE, "");
    View view;
    if (!view.term.enter())
        return 1;
    view.clock.start();
    view.reload();
    while (!view.done && !interrupted) {
        view.pollReader();
        view.draw(view.clock.elapsed() / 150);
        const int idle =
            view.term.attended() ? 150 : qBound(1, int(view.refreshAt - view.clock.elapsed()), 700);
        auto k = view.term.key(view.request.isValid() ? 25 : idle);
        if (!k.isEmpty())
            view.key(k);
        if (Console::paused()) {
            view.term.leave();
            Console::pause();
            if (!view.term.enter())
                return 1;
        }
    }
    return 0;
}
} // namespace glim
