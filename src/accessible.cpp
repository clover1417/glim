#include "accessible.h"
#include <QDBusArgument>
#include <QDBusConnection>
#include <QDBusConnectionInterface>
#include <QDBusMessage>
#include <QDBusObjectPath>
#include <QDBusPendingCall>
#include <QDBusReply>
#include <QDBusVariant>
#include <QElapsedTimer>
#include <QHash>
#include <QRegularExpression>
#include <QSet>
#include <algorithm>
#include <cmath>

namespace glim {
namespace {
constexpr uint windowCoordinates = 1, passwordRole = 40, activeState = 1;
constexpr int retryAfter = 10000, serviceLimit = 1000;
// Editors keep a whole file in one object. Only this much around the pointer is read.
constexpr int longText = 8000, nearby = 1500, mostPieces = 1200;
const QString accessibleApi = "org.a11y.atspi.Accessible", componentApi = "org.a11y.atspi.Component",
              textApi = "org.a11y.atspi.Text", registry = "org.a11y.atspi.Registry",
              rootPath = "/org/a11y/atspi/accessible/root";
constexpr QChar embedded(0xFFFC);

struct Node {
    QString bus, path;
    explicit operator bool() const {
        return !path.isEmpty() && !path.endsWith("/null");
    }
    bool operator==(const Node&) const = default;
};

Node nodeFrom(const QDBusArgument& arg) {
    Node node;
    QDBusObjectPath path;
    arg.beginStructure();
    arg >> node.bus >> path;
    arg.endStructure();
    node.path = path.path();
    return node;
}

// Part of a text object that belongs to one word.
struct Piece {
    Node node;
    int start, end;
    QString text;
    enum Gap { None, Space, Line } before; // What separates it from the previous piece.
};

// AT-SPI counts characters. QString counts UTF-16 units.
int characters(QStringView text) {
    return int(std::count_if(text.begin(), text.end(), [](QChar c) { return !c.isLowSurrogate(); }));
}

// Whether two boxes sit on one line of writing with no more than a word space between them.
bool adjacent(QRect a, QRect b, double space) {
    return a.top() < b.center().y() && a.bottom() > b.center().y() &&
           b.left() - a.right() < std::min(a.height(), b.height()) * space;
}
// Whether writing that started at the left edge of `text` continues in b.
bool nextLine(QRect text, QRect a, QRect b) {
    const int height = std::max(a.height(), b.height());
    const int pitch = b.center().y() - a.center().y();
    return pitch * 2 > height && pitch * 4 < height * 7 &&
           std::abs(b.left() - text.left()) * 2 < height * 3;
}

QRect rectFrom(const QVariantList& values, qsizetype at = 0) {
    return {values.value(at).toInt(), values.value(at + 1).toInt(), values.value(at + 2).toInt(),
            values.value(at + 3).toInt()};
}

// Converts between positions in KWin's frame and the coordinates of an application.
struct Scale {
    QPointF corner, origin;
    double unit;
    QPoint toWindow(QPoint p) const {
        return (origin + (QPointF(p) - corner) * unit).toPoint();
    }
    QRect fromWindow(QRect r) const {
        return QRectF((QPointF(r.topLeft()) - origin) / unit + corner, QSizeF(r.size()) / unit)
            .toAlignedRect();
    }
};
} // namespace

struct Accessible::Session {
    const int patience;
    explicit Session(int patience) : patience(patience) {}
    QDBusConnection bus{QString{}};
    QHash<int, Node> applications;
    QHash<int, qint64> silent;
    QHash<int, double> units; // Confirmed on screen for each application.
    QSet<int> asked;
    QElapsedTimer clock, reading;

    static QDBusMessage message(const Node& node, const QString& api, const QString& method,
                                const QVariantList& args) {
        auto msg = QDBusMessage::createMethodCall(node.bus, node.path, api, method);
        msg.setArguments(args);
        return msg;
    }
    QVariantList call(const Node& node, const QString& api, const QString& method,
                      const QVariantList& args = {}) {
        const int left = std::min<int>(patience / 2, patience - int(reading.elapsed()));
        if (left <= 0)
            return {};
        const auto reply = bus.call(message(node, api, method, args), QDBus::Block, left);
        return reply.type() == QDBusMessage::ReplyMessage ? reply.arguments() : QVariantList{};
    }
    QVariant property(const Node& node, const QString& api, const QString& name) {
        const auto reply = call(node, "org.freedesktop.DBus.Properties", "Get", {api, name});
        return reply.isEmpty() ? QVariant{} : reply.first().value<QDBusVariant>().variant();
    }
    Node relative(const Node& node, const QString& api, const QString& method,
                  const QVariantList& args = {}) {
        const auto reply = call(node, api, method, args);
        return reply.isEmpty() ? Node{} : nodeFrom(reply.first().value<QDBusArgument>());
    }
    QVector<Node> children(const Node& node) {
        QVector<Node> result;
        const auto reply = call(node, accessibleApi, "GetChildren");
        if (reply.isEmpty())
            return result;
        const auto list = reply.first().value<QDBusArgument>();
        list.beginArray();
        while (!list.atEnd())
            result.append(nodeFrom(list));
        list.endArray();
        return result;
    }
    Node parent(const Node& node) {
        const auto value = property(node, accessibleApi, "Parent");
        return value.canConvert<QDBusArgument>() ? nodeFrom(value.value<QDBusArgument>()) : Node{};
    }
    uint role(const Node& node) {
        return call(node, accessibleApi, "GetRole").value(0).toUInt();
    }
    QRect extents(const Node& node) {
        const auto reply = call(node, componentApi, "GetExtents", {windowCoordinates});
        if (reply.isEmpty())
            return {};
        int x, y, w, h;
        const auto box = reply.first().value<QDBusArgument>();
        box.beginStructure();
        box >> x >> y >> w >> h;
        box.endStructure();
        return {x, y, w, h};
    }
    int length(const Node& node) {
        const auto value = property(node, textApi, "CharacterCount");
        return value.isValid() ? value.toInt() : -1;
    }

    // Applications share their text only while the desktop announces an assistive program.
    // The announcement outlives the session, so later logins need nothing.
    bool announce() {
        const auto desktop = QDBusConnection::sessionBus();
        const auto properties = [](const QString& method, const QVariantList& args) {
            auto msg = QDBusMessage::createMethodCall("org.a11y.Bus", "/org/a11y/bus",
                                                      "org.freedesktop.DBus.Properties", method);
            msg.setArguments(QVariantList{"org.a11y.Status", "IsEnabled"} + args);
            return msg;
        };
        const QDBusReply<QDBusVariant> state =
            desktop.call(properties("Get", {}), QDBus::Block, serviceLimit);
        if (!state.isValid() || state.value().variant().toBool())
            return false;
        const auto reply = desktop.call(properties("Set", {QVariant::fromValue(QDBusVariant(true))}),
                                        QDBus::Block, serviceLimit);
        return reply.type() == QDBusMessage::ReplyMessage;
    }
    bool connect() {
        if (bus.isConnected())
            return true;
        auto desktop = QDBusConnection::sessionBus();
        if (!desktop.isConnected())
            return false;
        auto msg = QDBusMessage::createMethodCall("org.a11y.Bus", "/org/a11y/bus", "org.a11y.Bus",
                                                  "GetAddress");
        const QDBusReply<QString> address = desktop.call(msg, QDBus::Block, serviceLimit);
        if (!address.isValid() || address.value().isEmpty())
            return false;
        bus = QDBusConnection::connectToBus(address.value(), "glim-accessibility");
        return bus.isConnected();
    }
    // Chrome and Electron build the text of their pages after an assistive program has asked
    // a window for its attributes. The answer itself does not matter.
    void wake(int pid, const Node& window) {
        if (asked.contains(pid))
            return;
        asked.insert(pid);
        bus.asyncCall(message(window, accessibleApi, "GetAttributes", {}), patience / 2);
    }
    Node application(int pid) {
        if (const auto known = applications.value(pid))
            return known;
        applications.clear();
        for (const auto& node : children({registry, rootPath})) {
            const auto owner = call({"org.freedesktop.DBus", "/org/freedesktop/DBus"},
                                    "org.freedesktop.DBus", "GetConnectionUnixProcessID", {node.bus});
            if (!owner.isEmpty())
                applications.insert(owner.first().toInt(), node);
        }
        return applications.value(pid);
    }
    bool active(const Node& window) {
        const auto reply = call(window, accessibleApi, "GetState");
        if (reply.isEmpty())
            return false;
        QList<uint> bits;
        reply.first().value<QDBusArgument>() >> bits;
        return !bits.isEmpty() && bits.first() & (1u << activeState);
    }
    // Chrome places objects in the window but ranges of text in the page. An object that is
    // nothing but text shows the difference.
    QPoint displacement(Node node) {
        for (int depth = 0; depth < 5; ++depth) {
            const int size = length(node);
            if (size > 0 && size <= longText) {
                const auto body = extents(node);
                const auto text =
                    rectFrom(call(node, textApi, "GetRangeExtents", {0, size, windowCoordinates}));
                const auto excess = body.size() - text.size();
                if (std::abs(excess.width()) <= 2 && std::abs(excess.height()) <= 2)
                    return body.topLeft() - text.topLeft();
            }
            const auto parts = children(node);
            const auto part = std::find_if(parts.begin(), parts.end(),
                                           [&](const Node& child) { return length(child) > 0; });
            if (part == parts.end())
                break;
            node = *part;
        }
        return {};
    }
    Reading find(const Frame& frame, const Node& window, const Scale& scale);

    // Lists the words of an object in reading order. Some toolkits repeat the text of the
    // children in their parent, others mark each child with one placeholder character.
    void collect(const Node& node, QPoint point, QVector<Piece>& pieces, Piece::Gap& gap,
                 int depth = 0) {
        const int size = length(node);
        if (size <= 0 || pieces.size() > mostPieces)
            return;
        int offset = 0, end = size;
        if (size > longText) {
            const auto under =
                call(node, textApi, "GetOffsetAtPoint", {point.x(), point.y(), windowCoordinates});
            if (under.value(0, -1).toInt() < 0)
                return;
            offset = std::max(0, under.first().toInt() - nearby);
            end = std::min(size, under.first().toInt() + nearby);
        }
        const auto text = call(node, textApi, "GetText", {offset, end}).value(0).toString();
        const auto parts = depth < 6 && size <= longText ? children(node) : QVector<Node>{};
        if (!parts.isEmpty() && parts.size() != text.count(embedded)) {
            for (const auto& part : parts)
                collect(part, point, pieces, gap, depth + 1);
            return;
        }
        for (int i = 0, part = 0; i < text.size();) {
            if (text[i].isSpace()) {
                gap = text[i] == '\n' ? Piece::Line : std::max(gap, Piece::Space);
                ++i;
                ++offset;
            } else if (text[i] == embedded) {
                if (part < parts.size())
                    collect(parts[part++], point, pieces, gap, depth + 1);
                ++i;
                ++offset;
            } else {
                int stop = i;
                while (stop < text.size() && !text[stop].isSpace() && text[stop] != embedded)
                    ++stop;
                const auto word = text.mid(i, stop - i);
                const int after = offset + characters(word);
                pieces.append({node, offset, after, word, std::exchange(gap, Piece::None)});
                offset = after;
                i = stop;
            }
        }
    }
};

Accessible::Accessible(int patience) : session(std::make_unique<Session>(patience)) {
    session->clock.start();
}
Accessible::~Accessible() = default;
bool Accessible::enable() {
    return session->connect() && session->announce();
}

Accessible::Reading Accessible::Session::find(const Frame& f, const Node& window, const Scale& scale) {
    const auto point = scale.toWindow(f.point);
    auto node = window;
    for (int depth = 0; depth < 64; ++depth) {
        const auto inner = relative(node, componentApi, "GetAccessibleAtPoint",
                                    {point.x(), point.y(), windowCoordinates});
        if (!inner || inner == node)
            break;
        node = inner;
    }
    if (role(node) == passwordRole)
        return {{}, true};
    for (int up = 0; up < 3 && length(node) <= 0; ++up)
        if (node = parent(node); !node)
            return {};
    if (length(node) <= 0)
        return {};
    if (role(node) == passwordRole)
        return {{}, true};
    const auto drift = displacement(node);
    // A link or a bold word is one part of its paragraph. The paragraph has text of its own.
    for (int up = 0; up < 6; ++up) {
        const auto outer = parent(node);
        const int size = outer ? length(outer) : 0;
        if (size <= 0 || size > longText)
            break;
        const auto text = call(outer, textApi, "GetText", {0, -1}).value(0).toString();
        if (std::all_of(text.begin(), text.end(), [](QChar c) { return c == embedded || c.isSpace(); }))
            break;
        node = outer;
    }
    QVector<Piece> pieces;
    auto gap = Piece::Line;
    collect(node, point, pieces, gap);
    if (pieces.isEmpty() || pieces.size() > mostPieces)
        return {};

    QVector<QDBusPendingCall> requests;
    for (const auto& piece : pieces)
        requests.append(bus.asyncCall(message(piece.node, textApi, "GetRangeExtents",
                                              {piece.start, piece.end, windowCoordinates}),
                                      patience / 2));
    // Buttons and table cells can follow each other without a separator, so distance decides
    // which words belong to one paragraph.
    Reading result;
    Token word;
    QRect last, written;
    const auto visible = f.image.rect().translated(f.origin);
    bool complete = false;
    auto finish = [&] {
        static const QRegularExpression readable("[\\p{L}\\p{N}]");
        if (word.text.contains(readable) && visible.contains(word.box))
            result.block.append(word);
        word = {};
    };
    for (int i = 0; i < pieces.size() && !complete; ++i) {
        requests[i].waitForFinished();
        const auto reply = requests[i].reply();
        if (reply.type() != QDBusMessage::ReplyMessage)
            return {};
        const auto box = scale.fromWindow(rectFrom(reply.arguments()).translated(drift));
        if (box.isEmpty())
            continue;
        const auto& piece = pieces[i];
        const bool sameObject = i && piece.node == pieces[i - 1].node;
        const bool wrapped = !word.text.isEmpty() && piece.before == Piece::None && sameObject;
        if (!wrapped && !(piece.before == Piece::None && adjacent(last, box, .2))) {
            finish();
            const bool follows =
                sameObject || adjacent(last, box, 1.25) || nextLine(written, last, box);
            if (piece.before == Piece::Line || !follows) {
                complete = result.block.indexAt(f.point) >= 0;
                if (complete)
                    break;
                result.block = {};
                written = {};
            }
        }
        word.text += piece.text;
        word.confidence = 100;
        if (word.box.isEmpty() || adjacent(word.box, box, .2))
            word.box |= box;
        else
            word.continuation = box;
        last = box;
        written |= box;
    }
    finish();
    if (result.block.indexAt(f.point) < 0)
        return {};
    result.block.quality = 100;
    result.block.exact = true;
    return result;
}

Accessible::Reading Accessible::read(const Frame& f, const Check& shown) {
    auto& s = *session;
    const auto& surface = f.surface;
    if (surface.pid <= 0 || s.clock.elapsed() < s.silent.value(surface.pid, -1))
        return {};
    s.reading.start();
    // An application without usable text costs one attempt, then the screen is read for a while.
    auto silence = [&]() -> Reading {
        s.applications.remove(surface.pid);
        s.silent[surface.pid] = s.clock.elapsed() + retryAfter;
        return {};
    };
    if (!s.connect())
        return silence();
    const auto app = s.application(surface.pid);
    if (!app)
        return silence();
    auto windows = s.children(app);
    if (windows.size() > 1)
        // The state tells the focused window from the others. Their size and text do the rest.
        std::ranges::stable_partition(
            windows, [&](const Node& window) { return s.active(window) == surface.focused; });
    bool fits = false;
    for (const auto& window : windows) {
        // Toolkits measure from different corners and in different units. The window's own size
        // tells which of KWin's rectangles it describes and how large one of its units is.
        const auto whole = s.extents(window);
        QPointF corner;
        double unit = 0;
        for (const auto& rect : {surface.frame, surface.client, surface.buffer}) {
            if (rect.isEmpty() || whole.isEmpty())
                continue;
            const double across = double(whole.width()) / rect.width(),
                         down = double(whole.height()) / rect.height();
            if (std::abs(across - down) < .01 && across > .4 && across < 4.1) {
                corner = rect.topLeft();
                unit = across;
                break;
            }
        }
        if (unit == 0)
            continue;
        fits = true;
        s.wake(surface.pid, window);
        // Chrome on a scaled display reports its window in logical units and the page in pixels.
        // The first word that matches the picture settles which unit an application uses.
        const QPointF shift = corner - QPointF(surface.frame.topLeft());
        const auto known = s.units.constFind(surface.pid);
        QVector<double> candidates{unit};
        if (surface.scale != 1)
            candidates.append(unit * surface.scale);
        if (known != s.units.constEnd() && candidates.contains(*known))
            candidates = {*known};
        for (const double candidate : candidates) {
            auto reading = s.find(f, window, {shift, QPointF(whole.topLeft()), candidate});
            if (reading.secret)
                return reading;
            const int hit = reading.block.indexAt(f.point);
            if (hit < 0 || (candidates.size() > 1 && reading.block.words[hit].key().size() < 3) ||
                !shown(reading.block.words[hit]))
                continue;
            s.units[surface.pid] = candidate;
            return reading;
        }
    }
    return fits ? Reading{} : silence();
}

} // namespace glim
