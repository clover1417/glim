#!/usr/bin/env python3
"""Looks words up on private desktops: run.py BUILD DESKTOP...

BUILD can also be the folder where Glim is installed.

On Windows the only desktop is the one in use: run.py BUILD windows.

Every desktop gets its own bus, home, screen, keyboard and pointer, so nothing
reaches the session this is started from. Every requested desktop must run."""
import json
import os
import re
import select
import shutil
import signal
import struct
import subprocess
import sys
import tempfile
import time
from pathlib import Path

ALT, CTRL, F6, F8 = 56, 29, 64, 66
WIDTH, HEIGHT = 1920, 1080
WINDOWS = sys.platform == "win32"
if WINDOWS:
    import ctypes
    WIDTH, HEIGHT = (ctypes.windll.user32.GetSystemMetrics(i) for i in (0, 1))
HERE = Path(__file__).resolve().parent

X11 = {
    "xfce": ["xfwm4", "--compositor=off"],
    "cinnamon": ["cinnamon"],
    "mate": ["marco"],
    "lxqt": ["openbox"],
    "plasma-x11": ["kwin_x11"],
    "i3": ["i3", "-c", "/dev/null"],
    "awesome": ["awesome"],
    "bspwm": ["bspwm", "-c", "/bin/true"],
    "icewm": ["icewm"],
    "fluxbox": ["fluxbox"],
    "herbstluftwm": ["herbstluftwm", "-c", "/bin/true"],
}
# The desktop, what it runs in when it needs a screen of another one, and its keyboard.
WAYLAND = {
    "kde": (["kwin_wayland", "--no-lockscreen", "--no-kactivities", "--virtual", "--xwayland",
             "--width", str(WIDTH), "--height", str(HEIGHT), "--socket", "glim-test"], None, "wayland"),
    "gnome": (["gnome-shell", "--headless", "--wayland", "--wayland-display", "glim-test",
               "--virtual-monitor", f"{WIDTH}x{HEIGHT}", "--unsafe-mode"], None, "gnome"),
    "sway": (["sway", "-c", str(HERE / "sway.conf")], None, "wayland"),
    "niri": (["niri", "-c", str(HERE / "niri.kdl")], "kde", "wayland"),
    "hyprland": (["Hyprland", "--config", str(HERE / "hyprland.lua")], "kde", "wayland"),
    "labwc": (["labwc"], "kde", "wayland"),
    "cosmic": (["cosmic-comp"], "kde", "wayland"),
}
OLDEST = {"kde": [6, 0], "niri": [25, 8], "labwc": [0, 8, 2]}
# These tell programs only about the keys of a real keyboard, which is the one of the outer desktop.
OUTER_KEYS = ("niri", "labwc", "cosmic")
# The shortcuts of the outer desktop would never reach the inner one.
# KWin draws an enlarged pointer into every picture after quick movement, which is all this test does.
KWIN = {"kwinrc": """[Plugins]
shakecursorEnabled=false
""",
    # The menu of Plasma, which lists the programs that KWin knows. A container has none.
    "menus/applications.menu": """<Menu><Name>Applications</Name><DefaultAppDirs/><Include><All/></Include></Menu>
"""}
OUTER = {
    "kwinrulesrc": """[General]
count=1
rules=1
[1]
Description=The inner desktop fills the screen
fullscreen=true
fullscreenrule=2
wmclassmatch=0
""",
    "kglobalshortcutsrc": """[kwin]
Window Resize=none,Alt+F8,Resize Window
""",
}
# A clear pointer in the format of libXcursor.
CLEAR = struct.pack("<4s15I2304x", b"Xcur", 16, 0x10000, 1, 0xfffd0002, 24, 28,
                    36, 0xfffd0002, 24, 1, 24, 24, 0, 0, 0)
DESKTOP_NAME = {"kde": "KDE", "gnome": "GNOME", "hyprland": "Hyprland", "plasma-x11": "KDE", "cosmic": "COSMIC"}


def displays():
    # Compositors can replace stale sockets while reusing the same display numbers.
    result = {}
    for path in Path("/tmp/.X11-unix").glob("X*"):
        if not path.name[1:].isdigit():
            continue
        try:
            info = path.lstat()
        except FileNotFoundError:
            continue
        result[int(path.name[1:])] = (info.st_ino, info.st_ctime_ns)
    return result


class Session:
    def __init__(self, name):
        self.name = name
        self.children = []
        self.failed = 0
        self.runtime = Path(os.environ.get("XDG_RUNTIME_DIR", tempfile.gettempdir()))
        self.log = open(Path(os.environ["HOME"]) / "log.txt", "w")

    def start(self, command, **extra):
        child = subprocess.Popen(command, stdout=self.log, stderr=self.log, **extra)
        self.children.append(child)
        return child

    def stop(self):
        for child in reversed(self.children):
            if child.poll() is None:
                child.terminate()
        for child in reversed(self.children):
            try:
                child.wait(3)
            except subprocess.TimeoutExpired:
                child.kill()

    def check(self, what, good, detail=""):
        self.failed += not good
        print(f"  {'ok  ' if good else 'FAIL'} {what}{'' if good else f'  {detail}'}", flush=True)

    def wayland(self, name, outer=None):
        command, inside, keyboard = WAYLAND[name]
        if not outer:
            settings = Path(os.environ["HOME"]) / ".config"
            settings.mkdir(exist_ok=True)
            for file, text in (KWIN | (OUTER if inside else {})).items():
                (settings / file).parent.mkdir(parents=True, exist_ok=True)
                (settings / file).write_text(text)
        if inside and not outer:
            self.wayland(inside, name)
            self.outer = os.environ["WAYLAND_DISPLAY"]
        if name in ("sway", "labwc"):
            pointers = Path(os.environ["HOME"]) / ".icons/clear/cursors"
            pointers.mkdir(parents=True)
            for shape in ("default", "left_ptr", "text"):
                (pointers / shape).write_bytes(CLEAR)
            # Before Sway 1.9 every program brings its own pointer.
            os.environ["XCURSOR_THEME"] = "clear"
        if name == "labwc":
            os.environ["WLR_BACKENDS"] = "wayland"
        if name == "cosmic":
            os.environ["COSMIC_BACKEND"] = "winit"
            # Global shortcuts in X11 applications: Modifiers
            setting = settings / "cosmic/com.system76.CosmicComp/v1/xwayland_eavesdropping"
            setting.parent.mkdir(parents=True)
            setting.write_text("(keyboard: Modifiers, pointer: false)")
        taken = displays()
        sockets = set(self.runtime.glob("wayland-*[0-9]")) | set(self.runtime.glob("glim-test"))
        os.environ["XDG_CURRENT_DESKTOP"] = DESKTOP_NAME.get(name, name)
        # A desktop that only lends its screen would answer on the bus of the one it holds.
        server = self.start(["dbus-run-session", "--", *command] if outer else command)
        for _ in range(200):
            fresh = [p for p in [*self.runtime.glob("wayland-*[0-9]"), *self.runtime.glob("glim-test")]
                     if p not in sockets and p.is_socket()]
            if fresh or server.poll() is not None:
                break
            time.sleep(.05)
        if not fresh:
            raise RuntimeError(f"{command[0]} did not start")
        os.environ["WAYLAND_DISPLAY"] = fresh[0].name
        time.sleep(2)
        if name == "labwc":
            os.environ["LABWC_PID"] = str(server.pid)
            if not old(name):
                os.environ["LABWC_VER"] = ".".join(map(str, version(name)))
        for variable, pattern in (("SWAYSOCK", "sway-ipc.*"), ("NIRI_SOCKET", "niri.*.sock")):
            for path in self.runtime.glob(pattern):
                os.environ[variable] = str(path)
        for pattern in ("xauth_*", ".mutter-Xwaylandauth.*"):
            for path in self.runtime.glob(pattern):
                os.environ["XAUTHORITY"] = str(path)
        for path in self.runtime.glob("hypr/*"):
            os.environ["HYPRLAND_INSTANCE_SIGNATURE"] = path.name
        for _ in range(60):
            if fresh := displays().items() - taken.items():
                os.environ["DISPLAY"] = f":{min(fresh)[0]}"
                break
            time.sleep(.05)
        return keyboard

    def shell(self, method, *arguments):
        return subprocess.run(["gdbus", "call", "--session", "--dest", "org.gnome.Shell", "--object-path",
                               "/org/gnome/Shell", "--method", method, *arguments], stdout=subprocess.PIPE,
                              stderr=self.log, text=True).stdout

    def advised(self):
        """Older desktops do not tell enough about their Wayland windows, and Glim says what helps."""
        self.glim()
        warning = self.until(lambda s: s.get("warning"), 2).get("warning", "")
        for advice in ("Xorg session", "X11 session", "niri 25.08 or newer", "labwc 0.8.2 or newer"):
            if advice in warning:
                self.check(f"asks for: {advice}", True)
                return None
        return warning

    def login_again(self, name):
        """GNOME reads new extensions at login, so Glim has to be started once before."""
        warning = self.advised()
        if warning is None:
            return None
        self.check("asks for a new login", "Log out" in warning, warning)
        self.stop()
        self.children.clear()
        for path in self.runtime.glob("glim-test*"):
            path.unlink()
        return self.wayland(name)

    def x11(self, name):
        os.environ["XDG_SESSION_TYPE"] = "x11"
        settings = Path(os.environ["HOME"]) / ".config"
        settings.mkdir(exist_ok=True)
        (settings / "kwinrc").write_text(KWIN["kwinrc"])
        os.environ["XDG_CURRENT_DESKTOP"] = DESKTOP_NAME.get(name, name)
        size = f"{WIDTH}x{HEIGHT}"
        options = subprocess.run(["Xvfb", "-help"], capture_output=True, timeout=5)
        extra = ["-crtcs", "1@" + size] if b"-crtcs" in options.stdout + options.stderr else []
        with tempfile.TemporaryFile() as ready:
            server = self.start(["Xvfb", "-displayfd", str(ready.fileno()), "-screen", "0", size + "x24",
                                 "-nolisten", "tcp", *extra], pass_fds=(ready.fileno(),))
            for _ in range(100):
                display = os.pread(ready.fileno(), 32, 0)
                if display.endswith(b"\n") and server.poll() is None:
                    os.environ["DISPLAY"] = f":{int(display)}"
                    break
                time.sleep(.05)
            else:
                raise RuntimeError("Xvfb did not start")
        if name == "plasma-x11":
            # A KDE login does this too. KWin waits for a shortcut service that the bus starts,
            # and without a screen that service crashes until KWin goes down with it.
            subprocess.run(["dbus-update-activation-environment", "DISPLAY"], check=True, timeout=5)
        manager = self.start(X11[name])
        time.sleep(4 if name == "cinnamon" else 1.5)
        if manager.poll() is not None:
            raise RuntimeError(f"{X11[name][0]} did not start")
        return "x11"

    def input(self, *words):
        self.keyboard.stdin.write(" ".join(map(str, words)) + " sync 0\n")
        self.keyboard.stdin.flush()
        return self.answer()

    def answer(self):
        if not WINDOWS and not select.select([self.keyboard.stdout], [], [], 10)[0]:
            raise RuntimeError("the desktop does not take keys")
        return self.keyboard.stdout.readline().strip()

    def press(self, *keys):
        self.input(*(w for key in keys for w in ("down", key)))

    def release(self, *keys):
        self.input(*(w for key in keys for w in ("up", key)))
        return self.until(lambda s: not s["visible"], 1.5)

    def page(self, name, *size, **environment):
        path = Path(os.environ["HOME"]) / f"{name}.words"
        program = "glim-test-page"
        if WINDOWS:
            # A program is known by the name of its file.
            program = Path(shutil.which(program)).with_name(f"{name}.exe")
            if not program.exists():
                shutil.copy(shutil.which("glim-test-page"), program)
        child = subprocess.Popen([program, name, *map(str, size)], stdout=open(path, "w"),
                                 stderr=self.log, env={**os.environ, **environment})
        self.children.append(child)
        child.words = path
        end = time.monotonic() + 15
        while not path.stat().st_size and time.monotonic() < end and child.poll() is None:
            time.sleep(.05)
        if not path.stat().st_size:
            raise RuntimeError(f"{name} did not open (exit code {child.poll()}, DISPLAY={os.getenv('DISPLAY')})")
        time.sleep(1)
        self.activate(child)
        return child

    def activate(self, page):
        if WINDOWS:
            active = self.input("activate", page.pid)
            end = time.monotonic() + 3
            while active != str(page.pid) and time.monotonic() < end:
                time.sleep(.05)
                active = self.input()
            if active != str(page.pid):
                raise RuntimeError(f"expected focus on process {page.pid}, got {active}")
        if self.kind == "x11":
            # Some window managers do not give the keyboard to a new window.
            self.input("move", WIDTH // 2, HEIGHT // 2, "click", 1)

    def settle(self, page):
        """Some window managers need a while to work through all titles, and then leave the keyboard to nobody."""
        # Refocusing X11 can interrupt pointer delivery. Wait for motion on the active page.
        self.activate(page)
        end = time.monotonic() + 60
        step = quick = 0
        while quick < 5 and time.monotonic() < end:
            before = page.words.stat().st_size
            # A 1000-pixel page covers the middle 80 pixels of our 1920-pixel screen
            # even when the window manager puts it against either edge.
            self.input("move", WIDTH // 2 + 30 * (step % 3 - 1), HEIGHT // 2)
            step += 1
            time.sleep(.1)
            quick = quick + 1 if page.words.stat().st_size > before else 0
        if quick < 5:
            raise RuntimeError("test page did not resume pointer events after the title changes")

    def picture(self, what, suffix=""):
        path = Path(os.environ.get("GLIM_PICTURES", os.environ["HOME"])) / f"{self.name}-{what}{suffix}.png"
        path.parent.mkdir(parents=True, exist_ok=True)
        done = subprocess.run(["glim-test-page", f"--{what}", path], stderr=self.log, timeout=20)
        return done.returncode == 0

    def recent(self):
        return json.loads(subprocess.check_output(["glim", "recent", "--json"]))["recent"]

    def status(self):
        text = subprocess.run(["glim", "status", "--json"], capture_output=True, text=True).stdout
        nothing = {"visible": False, "app": "", "word": "", "card_open_ms": 0, "scans": 0, "screenshot_error": ""}
        return {**nothing, **(json.loads(text) if text.startswith("{") else {})}

    def until(self, test, seconds=4):
        end = time.monotonic() + seconds
        while not test(state := self.status()) and time.monotonic() < end:
            time.sleep(.02)
        return state

    def glim(self):
        trace = {"WAYLAND_DEBUG": "1"} if os.environ.get("GLIM_LOGS") == "all" else {}
        self.reader = self.start(["glim", "serve"], env={**os.environ, **trace})
        if not self.until(lambda s: s.get("enabled"), 20).get("enabled"):
            raise RuntimeError(f"glim does not answer, its exit code is {self.reader.poll()}")
        time.sleep(.6)

    def seek(self, page, area=(.5, .5)):
        """Puts the pointer on a word of this page."""
        for y in range(0, 200, 11):
            for x in range(0, 400, 53):
                before = page.words.stat().st_size
                self.input("move", int(WIDTH * area[0]) + x, int(HEIGHT * area[1]) + y)
                for _ in range(10):
                    if page.words.stat().st_size > before:
                        break
                    time.sleep(.01)
                lines = page.words.read_text().split()
                if page.words.stat().st_size > before and lines[-1] != "-" and len(lines[-1]) > 4:
                    time.sleep(.1)
                    return page.words.read_text().split()[-1]
        return ""

    def uncovered(self, page):
        """A place where this page is in front, with room for a few words."""
        def reacts(x, y):
            before = page.words.stat().st_size
            self.input("move", x, y)
            time.sleep(.04)
            return page.words.stat().st_size > before
        for y in range(HEIGHT // 8, HEIGHT, HEIGHT // 10):
            for x in range(WIDTH // 6, WIDTH - WIDTH // 6, WIDTH // 12):
                if all(reacts(x + aside, y) for aside in (-WIDTH // 12, WIDTH // 8, 0)):
                    return x / WIDTH, y / HEIGHT
        return .5, .5

    def look(self, page, area=(.5, .5), keys=(ALT,), seconds=4):
        word = self.seek(page, area)
        self.press(*keys)
        state = self.until(lambda s: s["visible"], seconds)
        state["wanted"] = word
        return state


def version(name):
    text = subprocess.run([WAYLAND[name][0][0], "--version"], capture_output=True, text=True).stdout
    return [int(n) for n in re.findall(r"\d+", text)[:3]]


def old(name):
    """Whether this release is one that Glim cannot read Wayland windows from."""
    return name in OLDEST and version(name) < OLDEST[name]


def matches(state):
    return bool(state["wanted"]) and state["visible"] and state["word"].strip(".,") == state["wanted"].strip(".,")


def brief(state):
    keys = ("app", "backend", "word", "wanted", "visible", "expanded", "scans", "source", "warning",
            "screenshots", "screenshot_error")
    return {key: state.get(key) for key in keys}


def session(name):
    s = Session(name)
    aged = old(name)
    if name in WAYLAND and "kde" in (name, WAYLAND[name][1]):
        release = version("kde")[0]
        if name == "kde":
            os.environ["KDE_SESSION_VERSION"] = str(release)
        if release == 5:
            # Its Xwayland crashes on the graphics device of a machine without a graphics card.
            os.environ["KWIN_COMPOSE"] = "Q"
    try:
        subprocess.run(["glim", "set", "general", "online=false"], check=True, stdout=s.log)
        kind = name if WINDOWS else s.wayland(name) if name in WAYLAND else s.x11(name)
        if name == "gnome":
            # A new user is greeted by a dialog that takes the keyboard and the pointer.
            subprocess.run(["gsettings", "set", "org.gnome.shell", "welcome-dialog-last-shown-version", "999"],
                           stderr=s.log)
            kind = s.login_again(name)
            if not kind:
                raise RuntimeError("GNOME capture unavailable")
            if os.environ.get("GLIM_LOGS"):
                s.start(["dbus-monitor", "--session", "interface='org.glim.Desktop'"])
        elif aged and s.advised() is None:
            raise RuntimeError(f"{name} capture unavailable")
        s.kind = kind
        display = {"WAYLAND_DISPLAY": s.outer} if name in OUTER_KEYS else {}
        s.keyboard = subprocess.Popen(["glim-test-input", kind], stdin=subprocess.PIPE, stdout=subprocess.PIPE,
                                      stderr=s.log, text=True, env={**os.environ, **display})
        s.children.append(s.keyboard)
        if s.answer() != "ready":
            raise RuntimeError("no fake keyboard on this desktop")
        first = s.page("glim.test.first")
        if name == "gnome":
            # The pointer can start in the corner that opens an overview of all windows when it moves.
            s.input("move", WIDTH // 2, HEIGHT // 2)
            # The end of the start opens it too. Closing it earlier would leave it stuck.
            ready = "Main.layoutManager._startingUp ? 'later' : (Main.overview.hide(), 'ready')"
            for _ in range(80):
                if "ready" in s.shell("org.gnome.Shell.Eval", ready):
                    break
                time.sleep(.5)
            time.sleep(1)
        s.glim()
        state = s.look(first)
        s.check(f"looks up a word ({state.get('backend')}, first card after {state['card_open_ms']:.0f} ms)",
                matches(state) and state["app"].lower().endswith("glim.test.first"), brief(state))
        s.input("down", F6, "wait", 40, "up", F6)
        state = s.until(lambda s: s.get("expanded"), 1.5)
        s.check("Alt+F6 opens the details", state.get("expanded"), brief(state))
        s.input("down", F8, "wait", 40, "up", F8)
        state = s.until(lambda s: s.get("screenshots"), 5)
        s.check("Alt+F8 copies the screen", state.get("screenshots") == 1 and not state["screenshot_error"]
                and (kind not in ("x11", "windows") or s.picture("copied")), brief(state))
        time.sleep(.5)  # Keep this word long enough to enter Recent.
        state = s.release(ALT)
        s.check("closes with the key", not state["visible"], brief(state))
        state = s.look(first, (.4, .4))
        s.check(f"reads another word ({state['card_open_ms']:.0f} ms)", matches(state), brief(state))
        s.release(ALT)
        # The desktop closes connections that nobody reads.
        subprocess.run(["glim-test-page", "--titles", "60000"], stderr=s.log, timeout=40)
        s.settle(first)
        state = s.look(first)
        s.check("reads after many changes in other windows", matches(state), brief(state))
        s.release(ALT)
        state = s.look(first, keys=(CTRL, ALT), seconds=.7)
        s.check("leaves Ctrl+Alt to others", not state["visible"], brief(state))
        s.release(ALT, CTRL)
        second = s.page("glim.test.second", 500, 300)
        state = s.look(first, s.uncovered(first))
        if WINDOWS:
            state["foreground_pid"] = s.input()
            s.check("keeps the second window focused during lookup", state["foreground_pid"] == str(second.pid),
                    {"expected": second.pid, "actual": state["foreground_pid"]})
        # labwc does not tell where windows are, so the one in use stands for all.
        s.check("reads a window beside the one in use",
                matches(state) and (name == "labwc" or state["app"].lower().endswith("glim.test.first")),
                brief(state))
        s.release(ALT)
        second.kill()
        second.wait()
        # Some window managers open a new window behind the one in use.
        first.kill()
        first.wait()
        if name in WAYLAND:
            xwayland = s.page("glim.test.xwayland", QT_QPA_PLATFORM="xcb")
            # The window has the keyboard after a moment, which changes the way of the keys on COSMIC.
            time.sleep(1)
            for check, area in ("reads an XWayland window", (.5, .5)), ("reads it again", (.4, .4)):
                state = s.look(xwayland, area)
                if name == "cosmic":
                    # The pointer is in the first picture and can hide a letter.
                    state |= s.until(lambda now: matches({**state, **now}), 1)
                s.check(check, matches(state), brief(state))
                s.release(ALT)
                time.sleep(.3)
            xwayland.kill()
            time.sleep(.5)
        subprocess.run(["glim", "off"], check=True, stdout=s.log)
        before, recent = s.status(), s.recent()
        previous = s.reader
        s.reader = s.start(["glim", "serve", "--replace"])
        state = s.until(lambda now: now.get("pid") == s.reader.pid and previous.poll() is not None, 8)
        restored = s.recent() if state.get("pid") == s.reader.pid else None
        s.check("updates the paused reader with its recent lookups",
                state.get("pid") == s.reader.pid and not state.get("enabled") and
                state.get("lookups") == before.get("lookups") and bool(recent) and
                restored == recent and previous.returncode is not None,
                {"pid": state.get("pid"), "expected_pid": s.reader.pid, "old_exit": previous.returncode,
                 "enabled": state.get("enabled"), "lookups": [before.get("lookups"), state.get("lookups")],
                 "recent_count": len(recent), "same_history": restored == recent})
        subprocess.run(["glim", "on"], check=True, stdout=s.log)
        first = s.page("glim.test.local")
        state = s.look(first)
        s.check("local lookup without a network request",
                matches(state) and state.get("online") is False and state.get("requests") == 0,
                brief(state))
        s.release(ALT)
        first.kill()
        first.wait()
        secret = s.page("org.keepassxc.KeePassXC")
        scans = s.status()["scans"]
        state = s.look(secret, seconds=.7)
        s.check("never reads a password manager",
                state["wanted"] and not state["visible"] and s.status()["scans"] == scans, brief(state))
        s.release(ALT)
        secret.kill()
        secret.wait()
        first = s.page("glim.test.first")
        s.reader.kill()
        s.reader.wait()
        s.glim()
        state = s.look(first)
        s.check("works again after a crash", matches(state), brief(state))
        s.release(ALT)
        if name == "gnome":
            # The lock screen switches extensions off and on.
            for action in ("Disable", "Enable"):
                s.shell(f"org.gnome.Shell.Extensions.{action}Extension", "glim@clover1417.github.io")
                time.sleep(.5)
            state = s.look(first)
            s.check("works again after the lock screen", matches(state), brief(state))
            s.release(ALT)
        if WINDOWS:
            first.kill()
            first.wait()
        started = time.monotonic()
        settings = s.start(["glim", "gui"])
        if WINDOWS:
            active = s.input()
            while settings.poll() is None and active != str(settings.pid) and time.monotonic() - started < 30:
                time.sleep(.5)
                active = s.input("caption", settings.pid)
            elapsed = time.monotonic() - started
            print(f"  Settings after {elapsed:.2f}s: PID {settings.pid}, foreground {active}", flush=True)
            opened = settings.poll() is None and active == str(settings.pid)
            if opened:
                time.sleep(.5)
        else:
            time.sleep(4)
            opened = settings.poll() is None
        if kind in ("x11", "windows"):
            opened = s.picture("screen") and opened
            if opened:
                for pane in ("appearance", "applications"):
                    s.input("down", CTRL, "down", 15, "up", 15, "up", CTRL, "wait", 500)
                    opened = s.picture("screen", "-" + pane) and settings.poll() is None and opened
        s.check("opens the settings", opened, f"exit code {settings.poll()}")
        settings.kill()
        subprocess.run(["glim", "quit"], check=True, stdout=s.log)
        try:
            subprocess.run(["glim", "on"], check=True, stdout=s.log)
            s.reader.wait(5)
            state = s.status()
            s.check("restarts immediately after quitting",
                    state.get("enabled") and state.get("pid") != s.reader.pid and
                    state.get("online") is False and not s.recent(), brief(state))
        finally:
            subprocess.run(["glim", "quit"], check=True, stdout=s.log)
        s.check("quits", not s.until(lambda s: not s.get("running", True)).get("running", True))
    except RuntimeError as problem:
        s.check("starts", False, problem)
    finally:
        s.stop()
    return s.failed


def main():
    build = Path(sys.argv[1]).resolve()
    if sys.argv[2] == "--inside":
        sys.exit(session(sys.argv[3]) > 0)
    if WINDOWS:
        home = tempfile.mkdtemp(prefix="glim-")
        os.environ.update(HOME=home, XDG_CONFIG_HOME=home, XDG_RUNTIME_DIR=Path(home).as_posix(),
                          QT_FORCE_STDERR_LOGGING="1",
                          PATH=f"{build};{os.environ['PATH']}")
        print("windows", flush=True)
        failed = session("windows")
        print((Path(home) / "log.txt").read_text(errors="replace")[-3000:] if failed else "all passed")
        sys.exit(failed > 0)
    failed = []
    sockets = Path("/tmp/.X11-unix")
    if not sockets.exists():
        sockets.mkdir()
        sockets.chmod(0o1777)
    with tempfile.TemporaryDirectory(prefix="glim-") as temp:
        prefix = build
        if (build / "CMakeCache.txt").exists():
            prefix = Path(temp) / "prefix"
            subprocess.run(["cmake", "--install", build, "--prefix", prefix], check=True, stdout=subprocess.DEVNULL)
            for tool in ("glim-test-input", "glim-test-page"):
                shutil.copy(build / tool, prefix / "bin" / tool)
            # KWin shows windows only to the program that this file names.
            entry = prefix / "share/applications/glim.desktop"
            entry.write_text(re.sub(r'Exec=".*?"', f'Exec="{prefix}/bin/glim"', entry.read_text()))
        if not (prefix / "bin/glim").is_file():
            sys.exit(f"No Glim installed under {prefix}")
        for name in sys.argv[2:]:
            command = WAYLAND[name][0] if name in WAYLAND else X11[name]
            if not shutil.which(command[0]):
                print(f"{name}: FAIL, {command[0]} is not installed")
                failed.append(name)
                continue
            print(name, flush=True)
            home = Path(temp) / name
            runtime = Path(temp) / "run"
            shutil.rmtree(runtime, ignore_errors=True)
            runtime.mkdir(mode=0o700)
            home.mkdir()
            kept = ("LIBGL", "MESA", "GALLIUM", "LP_", "LD_", "GLIM_")
            keep = {k: v for k, v in os.environ.items() if k.startswith(kept)}
            environment = {
                **keep, "HOME": str(home), "XDG_RUNTIME_DIR": str(runtime), "LANG": "C.UTF-8", "USER": "tester",
                "PATH": f"{prefix}/bin:{os.environ['PATH']}", "XDG_SESSION_TYPE": "wayland",
                "XDG_DATA_DIRS": f"{prefix}/share:{os.getenv('XDG_DATA_DIRS', '/usr/local/share:/usr/share')}",
                "INPUT_SIZE": f"{WIDTH}x{HEIGHT}", "NO_AT_BRIDGE": "1", "KWIN_WAYLAND_NO_PERMISSION_CHECKS": "1",
                "WLR_BACKENDS": "headless", "WLR_LIBINPUT_NO_DEVICES": "1", "HYPRLAND_NO_SD_NOTIFY": "1",
                "WLR_RENDERER": "pixman",
                "QT_FORCE_STDERR_LOGGING": "1",
            }
            if keep.get("GLIM_LOGS") == "all":
                environment["QT_LOGGING_RULES"] = "kwin_*.debug=true;KWIN_UTILS.debug=true"
            child = subprocess.Popen(["dbus-run-session", "--", sys.executable, __file__, build, "--inside", name],
                                     env=environment, start_new_session=True)
            try:
                bad = child.wait(200)
            except subprocess.TimeoutExpired:
                print("  FAIL does not finish")
                bad = True
            try:
                os.killpg(child.pid, signal.SIGKILL)
            except ProcessLookupError:
                pass
            if bad:
                failed.append(name)
                if logs := os.environ.get("GLIM_LOGS"):
                    if (home / "log.txt").exists():
                        print((home / "log.txt").read_text(errors="replace")[0 if logs == "all" else -3000:])
    print("failed: " + ", ".join(failed) if failed else "all passed")
    sys.exit(bool(failed))


if __name__ == "__main__":
    main()
