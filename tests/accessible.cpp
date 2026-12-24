// Plays an application on a private bus. It lays out text the way Chrome does on a display
// scaled to 125%: objects are placed in the window, ranges of text in the page.
#include "accessible.h"
#include <QApplication>
#include <QDBusArgument>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusMetaType>
#include <QDBusObjectPath>
#include <QDBusVariant>
#include <QDBusVirtualObject>
#include <QTextStream>
#include <QtConcurrentRun>
#include <unistd.h>
using namespace glim;
struct Reference {
    QString bus;
    QDBusObjectPath path;
};
struct Box {
    int x, y, w, h;
};
Q_DECLARE_METATYPE(Reference)
Q_DECLARE_METATYPE(Box)
QDBusArgument& operator<<(QDBusArgument& a, const Reference& r) {
    a.beginStructure();
    a << r.bus << r.path;
    a.endStructure();
    return a;
}
const QDBusArgument& operator>>(const QDBusArgument& a, Reference& r) {
    a.beginStructure();
    a >> r.bus >> r.path;
    a.endStructure();
    return a;
}
QDBusArgument& operator<<(QDBusArgument& a, const Box& b) {
    a.beginStructure();
    a << b.x << b.y << b.w << b.h;
    a.endStructure();
    return a;
}
const QDBusArgument& operator>>(const QDBusArgument& a, Box& b) {
    a.beginStructure();
    a >> b.x >> b.y >> b.w >> b.h;
    a.endStructure();
    return a;
}
namespace {
void check(bool ok, const char* msg) {
    if (!ok) {
        QTextStream(stderr) << "FAIL: " << msg << Qt::endl;
        std::exit(1);
    }
}
constexpr int letter = 10;
const QPoint page(20, 121);

struct Object {
    QString parent, text;
    uint role;
    QRect box; // In the window.
    QStringList children;
};
class Application : public QDBusVirtualObject {
    QHash<QString, Object> objects;
    QString root = "/org/a11y/atspi/accessible/root", name;
    Reference reference(const QString& path) const {
        return {name, QDBusObjectPath(path)};
    }
    QString under(const QString& path, QPoint point) const {
        for (const auto& child : objects[path].children)
            if (objects[child].box.contains(point)) {
                const auto deeper = under(child, point);
                return deeper.isEmpty() ? child : deeper;
            }
        return {};
    }

  public:
    explicit Application(QString bus) : name(std::move(bus)) {
        objects[root] = {{}, {}, 75, {}, {}};
        add("/application", root, 75, {});
        add("/window", "/application", 23, {0, 0, 1200, 700});
        add("/page", "/window", 95, {20, 121, 1160, 560});
        add("/paragraph", "/page", 73, {100, 200, 700, 30});
        write("/before", "/paragraph", "Alas, this humble ", {100, 205});
        write("/link", "/paragraph", "clinic", {280, 205}, 88);
        write("/after", "/paragraph", " of mine is watertight.", {340, 205});
        add("/menu", "/page", 110, {100, 300, 700, 80});
        write("/item", "/menu", "New conversation", {100, 305});
        write("/keys", "/menu", "Ctrl+N", {500, 305});
        write("/next", "/menu", "Search history", {100, 335});
        write("/password", "/page", "secret words", {100, 450}, 40);
        for (const auto& path : {"/paragraph", "/menu"})
            for (const auto& child : objects[path].children)
                objects[path].text += objects[child].text;
    }
    // A second window of the same size takes the focus.
    void openFront() {
        add("/front", "/application", 23, {0, 0, 1200, 700});
        add("/front_page", "/front", 95, {20, 121, 1160, 560});
        write("/greeting", "/front_page", "Terminal session", {280, 205});
    }
    void add(const QString& path, const QString& parent, uint role, QRect box) {
        objects[path] = {parent, {}, role, box, {}};
        if (!objects[parent].children.contains(path))
            objects[parent].children << path;
    }
    void write(const QString& path, const QString& parent, const QString& text, QPoint at,
               uint role = 116) {
        add(path, parent, role, {at, QSize(int(text.size()) * letter, 20)});
        objects[path].text = text;
    }
    QString introspect(const QString&) const override {
        return {};
    }
    bool handleMessage(const QDBusMessage& msg, const QDBusConnection& bus) override {
        const auto path = msg.path(), call = msg.member();
        const auto args = msg.arguments();
        const auto& object = objects[path];
        QVariant reply;
        if (call == "GetAddress")
            reply = qEnvironmentVariable("DBUS_SESSION_BUS_ADDRESS");
        else if (call == "GetChildren") {
            QDBusArgument list;
            list.beginArray(QMetaType::fromType<Reference>());
            for (const auto& child : object.children)
                list << reference(child);
            list.endArray();
            reply = QVariant::fromValue(list);
        } else if (call == "GetRole")
            reply = object.role;
        else if (call == "GetState")
            reply = QVariant::fromValue(QList<uint>{path == "/front" ? 2u : 0u, 0u});
        else if (call == "GetExtents")
            reply = QVariant::fromValue(
                Box{object.box.x(), object.box.y(), object.box.width(), object.box.height()});
        else if (call == "GetAccessibleAtPoint") {
            const auto hit = under(path, {args[0].toInt(), args[1].toInt()});
            reply =
                QVariant::fromValue(reference(hit.isEmpty() ? QString("/org/a11y/atspi/null") : hit));
        } else if (call == "GetText")
            reply = object.text.mid(args[0].toInt(),
                                    args[1].toInt() < 0 ? -1 : args[1].toInt() - args[0].toInt());
        else if (call == "GetRangeExtents") {
            const auto at = object.box.topLeft() - page;
            const int from = args[0].toInt(), to = args[1].toInt();
            bus.send(msg.createReply(
                QVariantList{at.x() + from * letter, at.y(), (to - from) * letter, 20}));
            return true;
        } else if (call == "Get") {
            QVariant value = args[1] == "Parent" ? QVariant::fromValue(reference(object.parent))
                                                 : QVariant(int(object.text.size()));
            reply = QVariant::fromValue(QDBusVariant(value));
        } else
            return false;
        return bus.send(msg.createReply(reply));
    }
};
} // namespace
int main(int argc, char** argv) {
    QApplication app(argc, argv);
    qDBusRegisterMetaType<Reference>();
    qDBusRegisterMetaType<Box>();
    auto bus = QDBusConnection::sessionBus();
    Application application(bus.baseService());
    check(bus.registerVirtualObject("/", &application, QDBusConnection::SubPath) &&
              bus.registerService("org.a11y.Bus") && bus.registerService("org.a11y.atspi.Registry"),
          "private bus");

    Accessible accessible(20000);
    // KWin measures the window without its shadow, 16 and 10 units inside the surface.
    const Surface surface{
        int(getpid()), {116, 110, 1168, 658}, {116, 110, 1168, 658}, {100, 100, 1200, 700}, 1.25};
    auto logical = [](QPoint window) { return (QPointF(window) / 1.25).toPoint() - QPoint(16, 10); };
    auto read = [&](QPoint window, Surface place) {
        QImage picture(1168, 658, QImage::Format_RGB32);
        const auto point = logical(window);
        Frame frame{picture, {}, point, false, true, true};
        frame.surface = place;
        // The picture agrees only with the correct unit and offset.
        auto shown = [&](const Token& word) {
            return word.text != "clinic" ||
                   (word.box.topLeft() - logical({280, 205})).manhattanLength() <= 2;
        };
        auto task = QtConcurrent::run([&] { return accessible.read(frame, shown); });
        while (!task.isFinished())
            QCoreApplication::processEvents();
        return task.result();
    };
    const auto link = read({310, 215}, surface);
    const int hit = link.block.indexAt(logical({310, 215}));
    check(link.block.text == "Alas, this humble clinic of mine is watertight." && hit >= 0 &&
              link.block.words[hit].text == "clinic" && link.block.exact && !link.secret,
          "a link is read together with its paragraph");
    check(read({530, 315}, surface).block.text == "Ctrl+N",
          "neighbours without a separator are told apart by distance");
    const auto secret = read({120, 460}, surface);
    check(secret.secret && secret.block.words.isEmpty(), "password fields are never read");
    auto stranger = surface;
    stranger.pid = 1;
    check(read({310, 215}, stranger).block.words.isEmpty(), "only the application under the pointer");
    application.openFront();
    check(read({310, 215}, surface).block.text == "Terminal session",
          "the window with the focus is told apart by its state");
    auto behind = surface;
    behind.focused = false;
    check(read({310, 215}, behind).block.text == "Alas, this humble clinic of mine is watertight.",
          "a window behind it is read when the pointer is there");
    QTextStream(stdout) << "PASS" << Qt::endl;
}
