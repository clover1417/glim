// This script runs only during a Wayland lookup. It tells where the pointer is and, when that
// changes, which window is under it and which windows cover parts of that one.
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
function has(r, p) {
    return p.x >= r.x && p.y >= r.y && p.x < r.x + r.width && p.y < r.y + r.height;
}
function meet(a, b) {
    return a.x < b.x + b.width && b.x < a.x + a.width && a.y < b.y + b.height && b.y < a.y + a.height;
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
function describe(w, p) {
    const order = workspace.stackingOrder;
    const covers = [];
    for (let i = order.indexOf(w) + 1; i < order.length; ++i) {
        const other = order[i].frameGeometry;
        // A window above that lets the pointer through is a transparent overlay.
        if (shown(order[i]) && meet(other, w.frameGeometry) && !has(other, p))
            covers.push(area(other));
    }
    return {
        // The text an application shares is about its windows, so what pops up is read from the screen.
        app: appId(owner(w)), id: String(w.internalId), pid: w.popupWindow ? 0 : w.pid,
        scale: w.output ? w.output.devicePixelRatio : 1,
        rect: area(w.frameGeometry), client: area(w.clientGeometry), buffer: area(w.bufferGeometry),
        covers: covers
    };
}
function point() {
    const p = workspace.cursorPos;
    const w = workspace.windowAt(p, 4).find(shown);
    const state = {x: p.x, y: p.y};
    const window = w ? describe(w, p) : {};
    const text = JSON.stringify(window);
    if (text !== last) {
        state.window = window;
        last = text;
    }
    callDBus("org.glim.Reader","/Glim","org.glim.Reader","Point",JSON.stringify(state));
}
send.timeout.connect(point);
workspace.cursorPosChanged.connect(function() {
    if (!send.active) send.start();
});
point();
