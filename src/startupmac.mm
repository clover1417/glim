#include "startup.h"
#import <ServiceManagement/ServiceManagement.h>

namespace glim {
static SMAppService* agent() {
    return [SMAppService agentServiceWithPlistName:@"io.github.clover1417.glim.reader.plist"];
}
Startup startupState() {
    switch (agent().status) {
    case SMAppServiceStatusEnabled:
        return Startup::On;
    case SMAppServiceStatusRequiresApproval:
        return Startup::Pending;
    case SMAppServiceStatusNotRegistered:
        return Startup::Off;
    default:
        return Startup::Unavailable;
    }
}
QString setStartAtLogin(bool enabled) {
    auto* service = agent();
    const auto status = service.status;
    if (status == SMAppServiceStatusNotFound)
        return "Open the installed Glim app to manage login items.";
    if ((enabled && status == SMAppServiceStatusEnabled) ||
        (!enabled && status == SMAppServiceStatusNotRegistered))
        return {};
    NSError* error = nil;
    if (!enabled) {
        if (![service unregisterAndReturnError:&error])
            return QString::fromNSString(error.localizedDescription);
    } else {
        if (status != SMAppServiceStatusRequiresApproval && ![service registerAndReturnError:&error])
            return QString::fromNSString(error.localizedDescription);
    }
    return {};
}
} // namespace glim
