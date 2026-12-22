// This script runs only during a Wayland lookup.
const send = new QTimer();
send.singleShot = true;
send.interval = 12;
function point() {
    const w = workspace.activeWindow;
    if (!w) return;
    const p = workspace.cursorPos;
    callDBus("org.glim.Reader","/Glim","org.glim.Reader","Position",
             String(w.internalId), String(p.x), String(p.y));
}
send.timeout.connect(point);
workspace.cursorPosChanged.connect(function() {
    if (!send.active) send.start();
});
point();
