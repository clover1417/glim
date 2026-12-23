#include "gnome.h"
#include "hyprland.h"
#include "niri.h"
#include "plasma.h"
#include "sway.h"
#include <wayland-client.h>
namespace glim {
std::unique_ptr<Desktop> Desktop::open(std::function<void()> changed) {
    if (qEnvironmentVariableIsEmpty("WAYLAND_DISPLAY"))
        return {};
    if (!qEnvironmentVariableIsEmpty("HYPRLAND_INSTANCE_SIGNATURE"))
        return std::make_unique<Hyprland>(std::move(changed));
    if (!qEnvironmentVariableIsEmpty("NIRI_SOCKET"))
        return std::make_unique<Niri>(std::move(changed));
    if (!qEnvironmentVariableIsEmpty("SWAYSOCK"))
        return std::make_unique<Sway>(std::move(changed));
    if (Gnome::running())
        return std::make_unique<Gnome>(std::move(changed));
    if (Plasma::running())
        return std::make_unique<Plasma>(std::move(changed));
    return {};
}
bool Desktop::layered() {
    // KWin keeps an X11 window above games that run through XWayland.
    if (qEnvironmentVariable("XDG_CURRENT_DESKTOP").contains("KDE"))
        return false;
    auto* display = wl_display_connect(nullptr);
    if (!display)
        return false;
    bool found = false;
    static constexpr wl_registry_listener listener{
        [](void* data, wl_registry*, uint32_t, const char* name, uint32_t) {
            if (!strcmp(name, "zwlr_layer_shell_v1"))
                *static_cast<bool*>(data) = true;
        },
        [](void*, wl_registry*, uint32_t) {}};
    wl_registry_add_listener(wl_display_get_registry(display), &listener, &found);
    wl_display_roundtrip(display);
    wl_display_disconnect(display);
    return found;
}
} // namespace glim
