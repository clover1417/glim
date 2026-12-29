#include "accessible.h"
#import <ApplicationServices/ApplicationServices.h>
#include <QElapsedTimer>
#include <QRegularExpression>

namespace glim {
namespace {
template <typename T> struct Release {
    void operator()(T value) const {
        CFRelease(value);
    }
};
template <typename T> using Owned = std::unique_ptr<std::remove_pointer_t<T>, Release<T>>;
Owned<CFTypeRef> get(AXUIElementRef element, CFStringRef attribute, CFTypeRef parameter = nullptr) {
    CFTypeRef result = nullptr;
    if (parameter)
        AXUIElementCopyParameterizedAttributeValue(element, attribute, parameter, &result);
    else
        AXUIElementCopyAttributeValue(element, attribute, &result);
    return Owned<CFTypeRef>(result);
}
bool extract(CFTypeRef value, AXValueType type, void* destination) {
    return value && CFGetTypeID(value) == AXValueGetTypeID() &&
           AXValueGetValue(static_cast<AXValueRef>(value), type, destination);
}
} // namespace

struct Accessible::Session {
    int patience;
};
Accessible::Accessible(int patience) : session(std::make_unique<Session>(patience)) {}
Accessible::~Accessible() = default;
bool Accessible::enable() {
    // Accessibility is optional. Only the user can grant it in System Settings.
    return false;
}
Accessible::Reading Accessible::read(const Frame& f, const Check& shown) {
    if (!AXIsProcessTrusted() || f.surface.pid <= 0)
        return {};
    QElapsedTimer elapsed;
    elapsed.start();
    const auto corner = f.surface.frame.topLeft();
    const auto at = corner + f.point;
    const auto position = CGPointMake(at.x(), at.y());
    Owned<AXUIElementRef> app(AXUIElementCreateApplication(f.surface.pid));
    if (!app)
        return {};
    AXUIElementSetMessagingTimeout(app.get(), session->patience / 1000.0f);
    AXUIElementRef target = nullptr;
    if (AXUIElementCopyElementAtPosition(app.get(), position.x, position.y, &target) !=
            kAXErrorSuccess ||
        !target)
        return {};
    Owned<AXUIElementRef> element(target);
    pid_t owner = 0;
    if (AXUIElementGetPid(target, &owner) != kAXErrorSuccess || owner != f.surface.pid)
        return {};
    AXUIElementSetMessagingTimeout(target, session->patience / 1000.0f);
    const auto role = get(target, kAXSubroleAttribute);
    if (role && CFEqual(role.get(), kAXSecureTextFieldSubrole))
        return {{}, true};
    Owned<AXValueRef> point(AXValueCreate(kAXValueTypeCGPoint, &position));
    CFRange hit{};
    if (!point ||
        !extract(get(target, kAXRangeForPositionParameterizedAttribute, point.get()).get(),
                 kAXValueTypeCFRange, &hit) ||
        hit.location < 0)
        return {};
    Owned<CFNumberRef> index(CFNumberCreate(nullptr, kCFNumberCFIndexType, &hit.location));
    auto line = get(target, kAXLineForIndexParameterizedAttribute, index.get());
    if (!line)
        return {};
    const auto range = get(target, kAXRangeForLineParameterizedAttribute, line.get());
    CFRange bounds{};
    if (!extract(range.get(), kAXValueTypeCFRange, &bounds) || bounds.location < 0 ||
        bounds.length < 1 || bounds.length > 1024)
        return {};
    const auto string = get(target, kAXStringForRangeParameterizedAttribute, range.get());
    if (!string || CFGetTypeID(string.get()) != CFStringGetTypeID())
        return {};
    const auto text = QString::fromCFString(static_cast<CFStringRef>(string.get()));
    if (text.size() != bounds.length)
        return {};
    static const QRegularExpression token(R"(\S+)");
    auto words = token.globalMatch(text);
    Reading result;
    while (words.hasNext()) {
        if (elapsed.elapsed() > session->patience)
            return {};
        const auto word = words.next();
        const auto span = CFRangeMake(bounds.location + word.capturedStart(), word.capturedLength());
        Owned<AXValueRef> part(AXValueCreate(kAXValueTypeCFRange, &span));
        CGRect box;
        if (!part || !extract(get(target, kAXBoundsForRangeParameterizedAttribute, part.get()).get(),
                              kAXValueTypeCGRect, &box))
            return {};
        auto rect = QRectF(box.origin.x, box.origin.y, box.size.width, box.size.height)
                        .toAlignedRect()
                        .translated(-corner);
        if (QRect(f.origin, f.image.size()).contains(rect))
            result.block.append(word.captured(), rect);
    }
    const auto selected = result.block.indexAt(f.point);
    if (selected < 0 || !shown(result.block.words[selected]))
        return {};
    result.block.exact = true;
    return result;
}
} // namespace glim
