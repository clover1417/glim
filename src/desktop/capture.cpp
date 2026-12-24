#include "capture.h"
#include "desktop.h"
#include "ext-foreign-toplevel-list-v1.h"
#include "ext-image-capture-source-v1.h"
#include "ext-image-copy-capture-v1.h"
#include "screencopy.h"
#include <QDeadlineTimer>
#include <QList>
#include <QMutexLocker>
#include <poll.h>
#include <sys/mman.h>
#include <unistd.h>
#include <wayland-client.h>
namespace glim {
namespace {
struct Toplevel {
    ext_foreign_toplevel_handle_v1* handle;
    QString identifier;
};
struct Output {
    wl_output* handle;
    uint32_t global;
    QString name;
    uint32_t transform = WL_OUTPUT_TRANSFORM_NORMAL;
};
QImage::Format formatOf(uint32_t shm) {
    switch (shm) {
    case WL_SHM_FORMAT_ARGB8888:
    case WL_SHM_FORMAT_XRGB8888:
        return QImage::Format_RGB32;
    case WL_SHM_FORMAT_ABGR8888:
    case WL_SHM_FORMAT_XBGR8888:
        return QImage::Format_RGBX8888;
    case WL_SHM_FORMAT_ARGB2101010:
    case WL_SHM_FORMAT_XRGB2101010:
        return QImage::Format_RGB30;
    case WL_SHM_FORMAT_ABGR2101010:
    case WL_SHM_FORMAT_XBGR2101010:
        return QImage::Format_BGR30;
    default:
        return QImage::Format_Invalid;
    }
}
// Pixels shared with the compositor. Kept between copies because windows keep their size.
struct Buffer {
    uchar* pixels = nullptr;
    int bytes = 0;
    QSize size;
    int stride = 0;
    uint32_t format = 0;
    wl_buffer* handle = nullptr;
    void clear() {
        if (handle)
            wl_buffer_destroy(handle);
        if (pixels)
            munmap(pixels, bytes);
        *this = {};
    }
    bool fit(wl_shm* shm, QSize wanted, uint32_t kind, int line) {
        if (handle && size == wanted && format == kind && stride == line)
            return true;
        clear();
        if (formatOf(kind) == QImage::Format_Invalid || line < wanted.width() * 4)
            return false;
        const qint64 length = qint64(line) * wanted.height();
        if (length <= 0 || length > 256 * 1024 * 1024)
            return false;
        const int fd = memfd_create("glim-capture", MFD_CLOEXEC);
        if (fd < 0)
            return false;
        void* shared = ftruncate(fd, length)
                           ? MAP_FAILED
                           : mmap(nullptr, length, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
        if (shared != MAP_FAILED) {
            pixels = static_cast<uchar*>(shared);
            bytes = int(length);
            size = wanted;
            format = kind;
            stride = line;
            auto* pool = wl_shm_create_pool(shm, fd, bytes);
            handle = wl_shm_pool_create_buffer(pool, 0, size.width(), size.height(), stride, format);
            wl_shm_pool_destroy(pool);
        }
        ::close(fd);
        return handle;
    }
};
struct Copy {
    QSize size;
    std::optional<uint32_t> format;
    int stride = 0;
    uint32_t transform = WL_OUTPUT_TRANSFORM_NORMAL;
    bool flipped = false, described = false, ready = false, failed = false;
};
const ext_image_copy_capture_session_v1_listener sessionEvents{
    [](void* d, auto*, uint32_t w, uint32_t h) { static_cast<Copy*>(d)->size = QSize(w, h); },
    [](void* d, auto*, uint32_t format) {
        auto& copy = *static_cast<Copy*>(d);
        if (!copy.format && formatOf(format) != QImage::Format_Invalid)
            copy.format = format;
    },
    [](void*, auto*, wl_array*) {},
    [](void*, auto*, uint32_t, wl_array*) {},
    [](void* d, auto*) { static_cast<Copy*>(d)->described = true; },
    [](void* d, auto*) { static_cast<Copy*>(d)->failed = true; }};
const ext_image_copy_capture_frame_v1_listener frameEvents{
    [](void* d, auto*, uint32_t transform) { static_cast<Copy*>(d)->transform = transform; },
    [](void*, auto*, int32_t, int32_t, int32_t, int32_t) {},
    [](void*, auto*, uint32_t, uint32_t, uint32_t) {},
    [](void* d, auto*) { static_cast<Copy*>(d)->ready = true; },
    [](void* d, auto*, uint32_t) { static_cast<Copy*>(d)->failed = true; }};
const zwlr_screencopy_frame_v1_listener screenEvents{
    [](void* d, auto*, uint32_t format, uint32_t w, uint32_t h, uint32_t stride) {
        auto& copy = *static_cast<Copy*>(d);
        copy.size = QSize(w, h);
        copy.format = format;
        copy.stride = int(stride);
        copy.described = true;
    },
    [](void* d, auto*, uint32_t flags) { static_cast<Copy*>(d)->flipped = flags & 1; },
    [](void* d, auto*, uint32_t, uint32_t, uint32_t) { static_cast<Copy*>(d)->ready = true; },
    [](void* d, auto*) { static_cast<Copy*>(d)->failed = true; }};
const ext_foreign_toplevel_handle_v1_listener toplevelEvents{
    [](void*, auto*) {}, [](void*, auto*) {}, [](void*, auto*, const char*) {},
    [](void*, auto*, const char*) {},
    [](void* d, auto*, const char* id) {
        static_cast<Toplevel*>(d)->identifier = QString::fromUtf8(id);
    }};
} // namespace
QTransform upright(uint32_t transform) {
    QTransform turn;
    turn.rotate(-90.0 * (transform % 4));
    if (transform >= WL_OUTPUT_TRANSFORM_FLIPPED)
        turn.scale(-1, 1);
    return turn;
}
struct WaylandCapture::Connection {
    wl_display* display = wl_display_connect(nullptr);
    wl_registry* registry = nullptr;
    wl_shm* shm = nullptr;
    uint32_t list = 0;
    ext_image_copy_capture_manager_v1* copier = nullptr;
    ext_foreign_toplevel_image_capture_source_manager_v1* windowSource = nullptr;
    ext_output_image_capture_source_manager_v1* outputSource = nullptr;
    zwlr_screencopy_manager_v1* screens = nullptr;
    std::vector<std::unique_ptr<Output>> outputs;
    Buffer buffer;

    template <typename T> void take(T*& slot, uint32_t id, const wl_interface& type, uint32_t version) {
        slot = static_cast<T*>(wl_registry_bind(registry, id, &type, version));
    }
    static void add(void* data, wl_registry*, uint32_t id, const char* type, uint32_t version) {
        auto& self = *static_cast<Connection*>(data);
        const QByteArrayView name(type);
        if (name == wl_shm_interface.name)
            self.take(self.shm, id, wl_shm_interface, 1);
        else if (name == wl_output_interface.name && version >= 4) {
            auto& output = self.outputs.emplace_back(std::make_unique<Output>(nullptr, id));
            self.take(output->handle, id, wl_output_interface, 4);
            static constexpr wl_output_listener listener{
                [](void* d, wl_output*, int32_t, int32_t, int32_t, int32_t, int32_t, const char*,
                   const char*,
                   int32_t transform) { static_cast<Output*>(d)->transform = uint32_t(transform); },
                [](void*, wl_output*, uint32_t, int32_t, int32_t, int32_t) {},
                [](void*, wl_output*) {},
                [](void*, wl_output*, int32_t) {},
                [](void* d, wl_output*, const char* text) {
                    static_cast<Output*>(d)->name = QString::fromUtf8(text);
                },
                [](void*, wl_output*, const char*) {}};
            wl_output_add_listener(output->handle, &listener, output.get());
        } else if (name == ext_foreign_toplevel_list_v1_interface.name)
            self.list = id;
        else if (name == ext_image_copy_capture_manager_v1_interface.name)
            self.take(self.copier, id, ext_image_copy_capture_manager_v1_interface, 1);
        else if (name == ext_foreign_toplevel_image_capture_source_manager_v1_interface.name)
            self.take(self.windowSource, id,
                      ext_foreign_toplevel_image_capture_source_manager_v1_interface, 1);
        else if (name == zwlr_screencopy_manager_v1_interface.name)
            self.take(self.screens, id, zwlr_screencopy_manager_v1_interface, 1);
        else if (name == ext_output_image_capture_source_manager_v1_interface.name)
            self.take(self.outputSource, id, ext_output_image_capture_source_manager_v1_interface, 1);
    }
    static void remove(void* data, wl_registry*, uint32_t id) {
        auto& self = *static_cast<Connection*>(data);
        std::erase_if(self.outputs, [id](const auto& output) {
            if (output->global != id)
                return false;
            wl_output_release(output->handle);
            return true;
        });
    }
    Connection() {
        if (!display)
            return;
        registry = wl_display_get_registry(display);
        static constexpr wl_registry_listener listener{add, remove};
        wl_registry_add_listener(registry, &listener, this);
        refresh();
        refresh();
    }
    ~Connection() {
        buffer.clear();
        if (display)
            wl_display_disconnect(display);
    }
    bool wait(const bool& done, const bool& failed, bool whole = false) {
        const QDeadlineTimer deadline(whole ? screenshotLimit : 500);
        while (!done && !failed) {
            while (wl_display_prepare_read(display))
                if (wl_display_dispatch_pending(display) < 0)
                    return false;
            wl_display_flush(display);
            pollfd fd{wl_display_get_fd(display), POLLIN, 0};
            if (done || failed || ::poll(&fd, 1, int(deadline.remainingTime())) <= 0) {
                wl_display_cancel_read(display);
                break;
            }
            if (wl_display_read_events(display) < 0 || wl_display_dispatch_pending(display) < 0)
                return false;
            // Closed in the middle of a message, which libwayland does not report.
            if (fd.revents & POLLHUP)
                break;
        }
        return done && !failed;
    }
    // Learns about screens that came or went since the last copy, and whether the desktop still
    // answers.
    bool refresh() {
        if (!display)
            return false;
        bool done = false;
        auto* callback = wl_display_sync(display);
        static constexpr wl_callback_listener listener{
            [](void* d, wl_callback*, uint32_t) { *static_cast<bool*>(d) = true; }};
        wl_callback_add_listener(callback, &listener, &done);
        wait(done, false);
        wl_callback_destroy(callback);
        return done;
    }
    // The list of windows is closed again at once. Titles change all day, and a desktop drops a
    // program that does not read about them.
    QImage window(const QString& identifier, QString& error, QRect part, QSize whole) {
        struct List {
            std::vector<std::unique_ptr<Toplevel>> windows;
            bool complete = false;
        } found;
        ext_foreign_toplevel_list_v1* handle = nullptr;
        take(handle, list, ext_foreign_toplevel_list_v1_interface, 1);
        static constexpr ext_foreign_toplevel_list_v1_listener listener{
            [](void* d, ext_foreign_toplevel_list_v1*, ext_foreign_toplevel_handle_v1* window) {
                auto& entry =
                    static_cast<List*>(d)->windows.emplace_back(std::make_unique<Toplevel>(window));
                ext_foreign_toplevel_handle_v1_add_listener(window, &toplevelEvents, entry.get());
            },
            [](void* d, ext_foreign_toplevel_list_v1*) { static_cast<List*>(d)->complete = true; }};
        ext_foreign_toplevel_list_v1_add_listener(handle, &listener, &found);
        ext_foreign_toplevel_list_v1_stop(handle);
        QImage image;
        if (wait(found.complete, false))
            for (const auto& entry : found.windows)
                if (entry->identifier == identifier)
                    image = copy(ext_foreign_toplevel_image_capture_source_manager_v1_create_source(
                                     windowSource, entry->handle),
                                 error, part, whole);
        for (const auto& entry : found.windows)
            ext_foreign_toplevel_handle_v1_destroy(entry->handle);
        ext_foreign_toplevel_list_v1_destroy(handle);
        return image;
    }
    QImage copy(ext_image_capture_source_v1* source, QString& error, QRect part, QSize whole) {
        // The first picture of a session comes at once. Later ones wait until something changes.
        Copy state;
        const bool pointer = part.isEmpty();
        auto* session = ext_image_copy_capture_manager_v1_create_session(
            copier, source, pointer ? EXT_IMAGE_COPY_CAPTURE_MANAGER_V1_OPTIONS_PAINT_CURSORS : 0);
        ext_image_copy_capture_session_v1_add_listener(session, &sessionEvents, &state);
        QImage image;
        if (wait(state.described, state.failed, pointer) && state.format &&
            buffer.fit(shm, state.size, *state.format, state.size.width() * 4)) {
            auto* frame = ext_image_copy_capture_session_v1_create_frame(session);
            ext_image_copy_capture_frame_v1_add_listener(frame, &frameEvents, &state);
            ext_image_copy_capture_frame_v1_attach_buffer(frame, buffer.handle);
            ext_image_copy_capture_frame_v1_damage_buffer(frame, 0, 0, buffer.size.width(),
                                                          buffer.size.height());
            ext_image_copy_capture_frame_v1_capture(frame);
            if (wait(state.ready, state.failed, pointer))
                image = picture(state.transform, part, whole);
            ext_image_copy_capture_frame_v1_destroy(frame);
        }
        ext_image_copy_capture_session_v1_destroy(session);
        ext_image_capture_source_v1_destroy(source);
        return check(image, error);
    }
    // The pixels of the last copy, independent of the buffer.
    QImage picture(uint32_t transform, QRect part = {}, QSize whole = {}) const {
        const QImage all(buffer.pixels, buffer.size.width(), buffer.size.height(), buffer.stride,
                         formatOf(buffer.format));
        const auto turn = QImage::trueMatrix(upright(transform), all.width(), all.height());
        auto area = all.rect();
        if (!part.isEmpty()) {
            const auto size = turn.mapRect(area).size();
            const auto pixels = QTransform::fromScale(double(size.width()) / whole.width(),
                                                      double(size.height()) / whole.height());
            area &= turn.inverted().mapRect(pixels.mapRect(QRectF(part))).toRect();
        }
        const QImage shared(all.constScanLine(area.y()) + area.x() * all.depth() / 8, area.width(),
                            area.height(), buffer.stride, all.format());
        const auto image = shared.format() == QImage::Format_RGB32
                               ? shared.copy()
                               : shared.convertToFormat(QImage::Format_RGB32);
        return image.transformed(upright(transform));
    }
    QImage check(QImage image, QString& error) {
        if (image.isNull()) {
            buffer.clear();
            error = "The desktop did not share its picture";
        }
        return image;
    }
    QImage copy(const Output& output, QRect part, QString& error) {
        Copy state;
        const bool pointer = part.isEmpty();
        auto* frame = pointer ? zwlr_screencopy_manager_v1_capture_output(screens, true, output.handle)
                              : zwlr_screencopy_manager_v1_capture_output_region(
                                    screens, false, output.handle, part.x(), part.y(), part.width(),
                                    part.height());
        zwlr_screencopy_frame_v1_add_listener(frame, &screenEvents, &state);
        QImage image;
        if (wait(state.described, state.failed, pointer) &&
            buffer.fit(shm, state.size, *state.format, state.stride)) {
            zwlr_screencopy_frame_v1_copy(frame, buffer.handle);
            if (wait(state.ready, state.failed, pointer)) {
                image = picture(output.transform);
                if (state.flipped)
                    image = image.transformed(upright(WL_OUTPUT_TRANSFORM_FLIPPED_180));
            }
        }
        zwlr_screencopy_frame_v1_destroy(frame);
        return check(image, error);
    }
};
WaylandCapture::WaylandCapture() : c(std::make_unique<Connection>()) {}
WaylandCapture::~WaylandCapture() = default;
void WaylandCapture::connect() const {
    if (!c->refresh())
        c = std::make_unique<Connection>();
}
QImage WaylandCapture::window(const QString& identifier, QString& error, QRect part,
                              QSize whole) const {
    QMutexLocker lock(&mutex);
    connect();
    if (c->shm && c->list && c->copier && c->windowSource)
        return c->window(identifier, error, part, whole);
    error = "This desktop does not share the pictures of its windows";
    return {};
}
QImage WaylandCapture::output(const QString& name, QString& error, QRect part, QSize whole) const {
    QMutexLocker lock(&mutex);
    connect();
    const bool shared = c->copier && c->outputSource;
    if (!c->shm || !(shared || c->screens)) {
        error = "This desktop does not share its screen";
        return {};
    }
    for (const auto& output : c->outputs) {
        if (output->name != name)
            continue;
        if (c->screens)
            return c->copy(*output, part, error);
        return c->copy(
            ext_output_image_capture_source_manager_v1_create_source(c->outputSource, output->handle),
            error, part, whole);
    }
    error = "Unknown screen " + name;
    return {};
}
} // namespace glim
