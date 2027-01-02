#import <AppKit/AppKit.h>
#include <QMenu>
#include <QMenuBar>
#include <QQuickWindow>
#include <QSettings>

@interface GlimPanes : NSObject <NSToolbarDelegate>
@property(nonatomic, assign) QQuickWindow* window;
@property(nonatomic, copy) NSArray<NSString*>* names;
@end

@implementation GlimPanes
- (NSArray*)toolbarDefaultItemIdentifiers:(NSToolbar*)toolbar {
    return self.names;
}
- (NSArray*)toolbarAllowedItemIdentifiers:(NSToolbar*)toolbar {
    return self.names;
}
- (NSArray*)toolbarSelectableItemIdentifiers:(NSToolbar*)toolbar {
    return self.names;
}
- (NSToolbarItem*)toolbar:(NSToolbar*)toolbar
        itemForItemIdentifier:(NSString*)name
    willBeInsertedIntoToolbar:(BOOL)insert {
    NSArray* symbols = @[ @"magnifyingglass", @"paintbrush", @"square.grid.2x2" ];
    NSToolbarItem* item = [[NSToolbarItem alloc] initWithItemIdentifier:name];
    item.label = name;
    item.tag = [self.names indexOfObject:name];
    item.image = [NSImage imageWithSystemSymbolName:symbols[item.tag] accessibilityDescription:name];
    item.target = self;
    item.action = @selector(selectPane:);
    return item;
}
- (void)selectPane:(NSToolbarItem*)item {
    QMetaObject::invokeMethod(self.window, "openPage", Q_ARG(int, int(item.tag)));
}
@end

namespace glim {
void installSettingsToolbar(QQuickWindow* window) {
    NSView* view = (__bridge NSView*)reinterpret_cast<void*>(window->winId());
    NSWindow* native = view.window;
    if (!native)
        return;
    GlimPanes* panes = [GlimPanes new];
    panes.window = window;
    NSMutableArray* names = [NSMutableArray array];
    for (const QString& name : window->property("pageNames").toStringList())
        [names addObject:name.toNSString()];
    if (names.count != 3)
        return;
    panes.names = names;
    NSToolbar* bar = [[NSToolbar alloc] initWithIdentifier:@"GlimSettings"];
    bar.delegate = panes;
    bar.allowsUserCustomization = NO;
    bar.displayMode = NSToolbarDisplayModeIconAndLabel;
    native.toolbarStyle = NSWindowToolbarStylePreference;
    native.toolbar = bar;
    [native standardWindowButton:NSWindowMiniaturizeButton].enabled = NO;
    [native standardWindowButton:NSWindowZoomButton].enabled = NO;
    window->setProperty("nativeToolbar", true);
    const int saved = QSettings().value("settingsPane", 0).toInt();
    if (saved >= 0 && saved < int(names.count))
        window->setProperty("pageIndex", saved);
    const auto sync = [window, panes, bar] {
        int index = window->property("pageIndex").toInt();
        bar.selectedItemIdentifier = panes.names[index];
        QSettings().setValue("settingsPane", index);
    };
    sync();
    QObject::connect(window, &QWindow::windowTitleChanged, window, sync);

    auto* menus = new QMenuBar;
    auto* file = menus->addMenu("File");
    auto* settings = file->addAction("Settings…", window, [window] {
        QMetaObject::invokeMethod(window, "openPage",
                                  Q_ARG(int, window->property("pageIndex").toInt()));
        window->show();
        window->requestActivate();
    });
    settings->setMenuRole(QAction::PreferencesRole);
    settings->setShortcut(QKeySequence(Qt::META | Qt::Key_Comma));
    file->addAction("Close", QKeySequence(Qt::META | Qt::Key_W), window, &QWindow::close);
    QObject::connect(window, &QObject::destroyed, menus, &QObject::deleteLater);
}
} // namespace glim
