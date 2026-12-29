#pragma once
#include <QSize>
#include <QString>
#include <memory>
#include <vector>
#include <wayland-client.h>
namespace glim {
// The reader thread and the input thread have separate displays and output objects.
struct WaylandConnection {
    struct Output {
        uint32_t global;
        wl_output* handle = nullptr;
        QString name{};
        QSize size{};
        uint32_t transform = WL_OUTPUT_TRANSFORM_NORMAL;
    };
    wl_display* display = wl_display_connect(nullptr);
    wl_registry* registry = display ? wl_display_get_registry(display) : nullptr;
    std::vector<std::unique_ptr<Output>> outputs;

    template <typename T> void take(T*& slot, uint32_t id, const wl_interface& type, uint32_t version) {
        slot = static_cast<T*>(wl_registry_bind(registry, id, &type, version));
    }
    void addOutput(uint32_t id);
    ~WaylandConnection() {
        if (display)
            wl_display_disconnect(display);
    }
};
} // namespace glim
