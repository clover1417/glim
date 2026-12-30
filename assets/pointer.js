// The target can change under a stationary pointer while a lookup or advance reading is active.
const send = new QTimer();
send.singleShot = true;
send.interval = 12;
let last = "";
function appId(w) {
    return String(w.resourceClass || w.desktopFileName || w.resourceName || "");
}
function area(r) {
    return [r.x, r.y, r.width, r.height];
}
function ownCard(w) {
    return appId(w).toLowerCase() === "glim" && !w.normalWindow;
}
function shown(w) {
    return !w.deleted && !w.minimized && !w.hidden && !w.hiddenByShowDesktop && !ownCard(w)
        && (w.onAllDesktops || w.desktops.includes(workspace.currentDesktop));
}
// Menus, lists and tips often have no name. They belong to the window that opened them.
function owner(w) {
    let up = w;
    while (up && !appId(up)) up = up.transientFor;
    return up || workspace.windowList().find(function(o) { return o.pid === w.pid && appId(o); }) || w;
}
function describe(w) {
    return {
        // A popup has its own capture ID and may not share the main window's accessibility tree.
        app: appId(owner(w)), id: String(w.internalId), pid: w.popupWindow ? 0 : w.pid,
        scale: w.output ? w.output.devicePixelRatio : 1,
        rect: area(w.frameGeometry), client: area(w.clientGeometry), buffer: area(w.bufferGeometry)
    };
}
function point() {
    const p = workspace.cursorPos;
    const w = workspace.windowAt(p, 4).find(shown);
    const state = {x: p.x, y: p.y};
    const window = w ? describe(w) : {};
    const text = JSON.stringify(window);
    if (text !== last) {
        state.window = window;
        last = text;
    }
    callDBus("org.glim.Reader","/Glim","org.glim.Reader","Point",JSON.stringify(state));
}
function schedule() {
    if (!send.active) send.start();
}
function observe(w) {
    w.frameGeometryChanged.connect(schedule);
    w.windowClassChanged.connect(schedule);
    w.stackingOrderChanged.connect(schedule);
    w.minimizedChanged.connect(schedule);
    schedule();
}
send.timeout.connect(point);
workspace.cursorPosChanged.connect(schedule);
workspace.windowAdded.connect(observe);
workspace.windowRemoved.connect(schedule);
for (const w of workspace.windowList()) observe(w);
point();
