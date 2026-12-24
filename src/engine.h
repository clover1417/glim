#pragma once
#include "card.h"
#include "lookups.h"
#include "reader.h"
#include "screen.h"
#include "texttrack.h"
#include "translation.h"
#include <QElapsedTimer>
#include <QFileSystemWatcher>
#include <QJsonObject>
#include <QProcess>
#include <QTemporaryDir>
#include <QThreadPool>
#include <QTimer>
#include <array>
#include <atomic>
#include <functional>
#include <optional>
namespace glim {
class Engine : public QObject {
    struct Slot {
        Block block;
        Page page, preview;
        quint64 signature = 0;
        QRect region;
        qint64 retry = 0;
        TextTrack track;
        qint64 used = 0, uncertainSince = 0, reviewed = 0, settleUntil = 0, confirmed = -1;
        Block pending;
        int checkedWord = -1;
    };
    // One look at the screen. The reader thread captures, compares and reads.
    struct Look {
        enum class Outcome { Nothing, Kept, Blank, Read };
        bool band = false, automatic = false, game = false;
        bool tracking = false, settling = false, recent = false;
        Frame frame;
        QRect area;
        TextTrack known;
        std::optional<quint64> seen;
        QRect covered;
        QImage cover;
        quint64 generation = 0;

        Outcome outcome = Outcome::Nothing;
        bool uncovered = false;
        Change change = Change::Gone, state = Change::Stable;
        quint64 hash = 0;
        QImage image;
        Block block;
        TextTrack track;
    };
    struct WordReview {
        QPoint point;
        int attempt = 0;
        QRect area;
        QImage pixels;
    } review;
    // Read while the hold delay runs. Shown once the keys have stayed down.
    std::optional<Look> ahead;
    Config config;
    Screen screen;
    Translation web;
    Reader reader;
    Card card;
    // Games are read on a thread of low priority. Elsewhere the user waits for the answer.
    QThreadPool pool, glance, gentle;
    QThreadPool& readers() {
        return target.game ? gentle : pool;
    }
    QTimer tick, debounce;
    QElapsedTimer clock;
    QFileSystemWatcher files;
    Target target;
    Pointer pointer;
    Slot subtitle;
    std::array<Slot, 6> hovers;
    Slot* visible = nullptr;
    Lookup shown;
    qint64 shownAt = 0;
    int lookups = 0;
    QVector<Lookup> history;
    int selected = -1;
    Definition detail, answer; // What the card shows, and what the service said about detailKey.
    QString detailKey;
    bool expanded = false, enabled = true, busy = false, verifying = false, early = false;
    qint64 nextPrefetch = 0, nextVerify = 0, nextHover = 0;
    int misses = 0;
    quint64 generation = 0;
    std::atomic<quint64> scans = 0;
    qint64 alertUntil = 0;
    QDateTime terms;
    double lastPrep = 0, lastPaint = 0;
    qint64 heldAt = 0;
    bool timing = false, opened = false, firstMeaning = false;
    double firstCard = 0, firstPaint = 0;
    QString warning, shotError, notice;
    qint64 keepUntil = 0;
    int copies = 0;
    qint64 reportDue = -1;
    bool retryReport = false;
    std::unique_ptr<QTemporaryDir> selection;
    QProcess selector;
    void copyShot(const QImage& image);
    void report(Shot type);
    void clear();
    void dismiss();
    int step();
    int idle() const;
    void wake();
    QDateTime watchFiles();
    void draw();
    void remember();
    void expand();
    void showAtPointer(Slot* fresh = nullptr);
    void prepare(bool band, bool automatic = false);
    void prefetch();
    void prepareGameText();
    bool logOpen = false;
    quint64 headerStamp = 0;
    qint64 lastMove = 0, pressedAt = -1;
    Slot* at(QPoint position);
    Slot& nextSlot();
    Look inspect(Look look, const Camera& camera);
    void finish(Slot& slot, const Look& look);
    void accept(Slot& slot, const Look& look);
    bool outdated(const Slot& slot) const;
    void verify(Slot& slot);
    void requestReview();
    bool holdThroughGap(Slot& slot, Change change);
    void translate(Slot& slot);

  public:
    explicit Engine(Config cfg);
    QVector<Lookup> recent() const {
        return history;
    }
    ~Engine() override;
    QString reload();
    void setEnabled(bool value);
    // Lets applications hand over their exact text. Calls told with a message for the user
    // if open applications have to start again first.
    void shareText(std::function<void(const QString&)> told);
    QJsonObject status() const;
    QStringList apps() const;
};
} // namespace glim
