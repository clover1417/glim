// Only window and process IDs, application names and logical geometry leave KWin.
const sync = new QTimer();
sync.singleShot = true;
sync.interval = 20;
function appId(w) {
    return String(w.resourceClass || w.desktopFileName || w.resourceName || "");
}
function area(r) {
    return [r.x, r.y, r.width, r.height];
}
function publish() {
    const w = workspace.activeWindow;
    const valid = w && (w.normalWindow || w.dialog) && !w.deleted;
    const rect = valid ? w.frameGeometry : null;
    const apps = [];
    for (const item of workspace.windowList()) {
        if (item.normalWindow && appId(item) && !apps.includes(appId(item)))
            apps.push(appId(item));
    }
    const state = {apps: apps, width:workspace.virtualScreenSize.width, height:workspace.virtualScreenSize.height};
    if (rect) {
        state.app = appId(w);
        state.id = String(w.internalId);
        state.pid = w.pid;
        state.scale = w.output ? w.output.devicePixelRatio : 1;
        state.rect = area(rect);
        state.client = area(w.clientGeometry);
        state.buffer = area(w.bufferGeometry);
    }
    callDBus("org.glim.Reader","/Glim","org.glim.Reader","Focus",JSON.stringify(state));
}
function observe(w) {
    function moved() {
        if (workspace.activeWindow === w) sync.start();
    }
    w.frameGeometryChanged.connect(moved);
    w.outputChanged.connect(moved);
    w.clientGeometryChanged.connect(moved);
    w.bufferGeometryChanged.connect(moved);
    w.windowClassChanged.connect(function() { sync.start(); });
    sync.start();
}
sync.timeout.connect(publish);
workspace.windowActivated.connect(publish);
workspace.windowAdded.connect(observe);
workspace.windowRemoved.connect(function() { sync.start(); });
for (const w of workspace.windowList()) observe(w);
publish();
