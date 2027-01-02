#include "startup.h"
#import <Foundation/Foundation.h>
#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QSaveFile>

namespace glim {
namespace {
// Glim is distributed both as a command and as an ad-hoc signed app. Neither
// needs an installed helper: launchd loads per-user agents at the next login.
NSString* const label = @"io.github.clover1417.glim.reader";
QString path() {
    return QDir::homePath() + "/Library/LaunchAgents/" + QString::fromNSString(label) + ".plist";
}
NSArray* arguments() {
    return @[ QCoreApplication::applicationFilePath().toNSString(), @"serve" ];
}
NSDictionary* entry() {
    auto* url = [NSURL fileURLWithPath:path().toNSString()];
    return [NSDictionary dictionaryWithContentsOfURL:url error:nullptr];
}
} // namespace
bool startsAtLogin() {
    auto* current = entry();
    return [current[@"Label"] isEqual:label] && [current[@"RunAtLoad"] isEqual:@YES] &&
           ![current[@"Disabled"] isEqual:@YES] && [current[@"ProgramArguments"] isEqual:arguments()];
}
QString setStartAtLogin(bool enabled) {
    const auto file = path();
    const QFileInfo info(file);
    auto* current = entry();
    if (info.isSymLink() || (info.exists() && ![current[@"Label"] isEqual:label]))
        return "This login item is managed outside Glim.";
    if (!enabled) {
        QFile agent(file);
        if (startsAtLogin() && !agent.remove())
            return agent.errorString();
        return {};
    }
    if (!QDir().mkpath(info.absolutePath()))
        return "Could not create the LaunchAgents folder.";
    NSDictionary* settings = @{
        @"Label" : label,
        @"ProgramArguments" : arguments(),
        @"RunAtLoad" : @YES,
        @"AssociatedBundleIdentifiers" : @[ @"io.github.clover1417.glim" ]
    };
    NSError* error = nil;
    NSData* data = [NSPropertyListSerialization dataWithPropertyList:settings
                                                              format:NSPropertyListXMLFormat_v1_0
                                                             options:0
                                                               error:&error];
    if (!data)
        return QString::fromNSString(error.localizedDescription);
    QSaveFile agent(file);
    const auto size = qint64(data.length);
    if (!agent.open(QIODevice::WriteOnly) ||
        agent.write(static_cast<const char*>(data.bytes), size) != size || !agent.commit())
        return agent.errorString();
    return {};
}
} // namespace glim
