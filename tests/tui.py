"""Exercise the installed CLI contract in a private terminal with a local reader stub."""

import contextlib
import fcntl
import json
import os
from pathlib import Path
import plistlib
import pty
import select
import signal
import socketserver
import struct
import subprocess
import sys
import tempfile
import termios
import threading
import time
import unittest


BINARY = str(Path(sys.argv.pop(1)).resolve())
LINUX = sys.platform.startswith("linux")
ESC = b"\033"
DOWN = ESC + b"[B"
RIGHT = ESC + b"[C"


class Reader(socketserver.StreamRequestHandler):
    def handle(self):
        verb = self.rfile.readline().strip().decode()
        self.server.verbs.append(verb)
        if verb in ("on", "off"):
            self.server.state["enabled"] = verb == "on"
        if verb == "recent" and self.server.hold:
            self.server.waiting.set()
            self.server.release.wait(3)
        self.wfile.write(json.dumps(self.server.state).encode() + b"\n")


class TerminalTest(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.root = root = Path(temp.name)
        self.path = root / "glim/glim.conf"
        self.path.parent.mkdir()
        self.path.write_text("# keep me\n[default]\nhold = Ctrl+Shift+K\n[app:Writer]\nmode = document\n")
        self.env = dict(os.environ, XDG_CONFIG_HOME=temp.name, XDG_RUNTIME_DIR=temp.name,
                        TERM="xterm-256color", GLIM_NO_MOTION="1", GLIM_NO_IMAGES="1")
        self.env.pop("NO_COLOR", None)
        self.server = server = socketserver.UnixStreamServer(str(root / "glim.sock"), Reader)
        server.verbs = []
        server.waiting = threading.Event()
        server.release = threading.Event()
        server.hold = False
        server.state = dict(enabled=True, online=True, app="Firefox", hold="Alt", expand="F6", backend="Wayland",
                            lookups=2, apps=["Reader", "Writer", "Maps"], recent=[
                                dict(word="light", contextual="ánh sáng", phrase="in the light"),
                                dict(word="bank", contextual="bờ sông", original="ngân hàng", type="n",
                                     before="On the ", after=" of a river.", phrase="river bank",
                                     sentence="Trên bờ sông.", note="note\x1b]2;bad\x07")])
        thread = threading.Thread(target=server.serve_forever, args=(0.03,))
        thread.start()
        self.addCleanup(server.server_close)
        self.addCleanup(thread.join)
        self.addCleanup(server.shutdown)
        self.addCleanup(server.release.set)

    @contextlib.contextmanager
    def session(self, *args):
        self.master, slave = pty.openpty()
        saved = termios.tcgetattr(slave)
        self.resize(96, 26)
        self.buffer = b""
        self.proc = subprocess.Popen([BINARY, *args], stdin=slave, stdout=slave,
                                     stderr=slave, env=self.env)
        try:
            self.expect(ESC + b"[?1049h")
            yield
            self.expect(ESC + b"[?25h" + ESC + b"[?1049l")
            self.assertEqual(self.proc.wait(timeout=3), 0)
            # XNU sets PENDIN when restoring ICANON and clears it on the next input.
            self.send(b"restored\n")
            self.assertTrue(select.select([slave], [], [], 1)[0])
            self.assertEqual(os.read(slave, 512), b"restored\n")
            self.assertEqual(termios.tcgetattr(slave), saved)
        finally:
            if self.proc.poll() is None:
                self.proc.kill()
                self.proc.wait()
            os.close(slave)
            os.close(self.master)

    def resize(self, cols, rows):
        fcntl.ioctl(self.master, termios.TIOCSWINSZ, struct.pack("HHHH", rows, cols, 0, 0))

    def send(self, keys):
        os.write(self.master, keys if isinstance(keys, bytes) else keys.encode())

    def expect(self, text):
        target = text if isinstance(text, bytes) else text.encode()
        end = time.monotonic() + 3
        while target not in self.buffer:
            timeout = end - time.monotonic()
            if timeout <= 0 or not select.select([self.master], [], [], timeout)[0]:
                self.fail(f"Missing {target}, exit={self.proc.poll()}: {self.buffer[-420:]!r}")
            self.buffer += os.read(self.master, 65536)
        before, _, self.buffer = self.buffer.partition(target)
        return before

    def test_live_view(self):
        with self.session("tui"):
            self.expect("ánh sáng")
            self.send(DOWN + b"\r")
            self.expect("ngân hàng")
            self.assertNotIn(b"\x1b]2;", self.expect("bad"))
            self.expect("(n)")
            self.server.state["recent"].insert(0, dict(word="new", contextual="mới"))
            self.server.state["lookups"] += 1
            self.expect("3 lookups")
            self.send(ESC)
            self.expect("mới")
            self.send("/bờ\r")
            self.expect("Find: bờ")
            self.send(b"\033[Z")
            self.expect("Native Wayland" if LINUX else "Google Translate")
            self.resize(30, 7)
            self.expect("Resize")
            self.resize(80, 24)
            self.expect("Native Wayland" if LINUX else "Google Translate")
            self.send("q")
        self.assertEqual(set(self.server.verbs), {"recent"})

    def drain(self, seconds):
        end = time.monotonic() + seconds
        seen = b""
        while (left := end - time.monotonic()) > 0:
            if select.select([self.master], [], [], left)[0]:
                seen += os.read(self.master, 65536)
        return seen

    def test_motion_waits_for_focus(self):
        self.env.pop("GLIM_NO_MOTION")
        water = "▀".encode()
        with self.session("tui"):
            self.expect("ánh sáng")
            self.assertIn(water, self.drain(0.6))
            self.send(ESC + b"[O")
            self.drain(0.3)
            self.server.state["lookups"] = 7
            quiet = self.drain(1.6)
            self.assertNotIn(water, quiet)
            self.assertIn(b"7 lookups", quiet)
            self.send(ESC + b"[I")
            self.assertIn(water, self.drain(0.6))
            self.send("q")

    def test_editor_and_profiles(self):
        with self.session("tui"):
            self.expect("Firefox")
            self.send("\t")
            self.expect("Default")
            self.send(b"\033[F\r")
            self.expect("Ctrl+Shift+K")
            self.send(DOWN + b"\rAlt\r")
            self.expect("Unsaved")
            self.send("s")
            self.expect("Saved Writer")
            self.assertIn("hold = Alt", self.path.read_text())
            self.send("a")
            self.expect("Maps")
            self.send("Studio\r")
            self.expect("Unsaved")
            self.send("s")
            self.expect("Saved Studio")
            self.send("d")
            self.expect("Remove the override")
            self.send("y")
            self.expect("Removed Studio")
            self.assertNotIn("[app:Studio]", self.path.read_text())
            self.send("wj\r100\r")
            self.expect("Unsaved")
            self.send("s")
            self.expect("invalid setting")
            self.assertNotIn("size =", self.path.read_text())
            self.send("\r19\rs")
            self.expect("Saved Appearance")
            self.assertIn("size = 19", self.path.read_text())
            self.send("v\rs")
            self.expect("Saved General")
            self.assertIn("wayland = false" if LINUX else "online = false", self.path.read_text())
            self.assertTrue(self.path.read_text().startswith("# keep me"))
            self.send("q")

    def test_external_change(self):
        with self.session("tui"):
            self.expect("Firefox")
            self.send(b"wj" + RIGHT)
            self.expect("Unsaved")
            other = self.path.read_text() + "\n[widget]\nsize = 22\n"
            self.path.write_text(other)
            self.send("s")
            self.expect("Configuration changed on disk")
            self.send(ESC + b"y")
            self.expect("22")
            self.send("q")
        self.assertEqual(self.path.read_text(), other)

    def test_keys_during_poll(self):
        self.env["NO_COLOR"] = "1"
        with self.session():
            self.expect("Firefox")
            self.server.hold = True
            self.assertTrue(self.server.waiting.wait(2))
            self.send(" ?")
            self.expect("Keyboard shortcuts")
            self.server.hold = False
            self.server.release.set()
            self.expect("PAUSED")
            self.send("?p")
            self.expect("Firefox")
            self.send("r")
            self.expect("Reader reloaded")
            self.proc.send_signal(signal.SIGTERM)
        self.assertEqual([v for v in self.server.verbs if v != "recent"], ["off", "on", "reload"])

    def test_external_editor(self):
        editor = self.root / "editor"
        editor.write_text('#!/bin/sh\nprintf "\\n[widget]\\nsize = 20\\n" >> "$1"\n')
        editor.chmod(0o700)
        self.env["VISUAL"] = str(editor)
        with self.session("tui"):
            self.expect("Firefox")
            self.send("e")
            self.expect(ESC + b"[?1049l")
            self.expect(ESC + b"[?1049h")
            self.expect("Reader reloaded")
            self.send("w")
            self.expect("Text size")
            self.expect("20")
            self.send("q")
        self.assertIn("size = 20", self.path.read_text())

    def test_disabled_reader_and_invalid_config(self):
        self.env["XDG_RUNTIME_DIR"] = str(self.path.parent)
        self.path.parent.chmod(0o700)
        self.path.write_text("[widget]\nsize = 100\n")
        with self.session("tui"):
            self.expect("invalid setting")
            self.expect("OFF")
            self.send("w")
            self.expect("Press E to fix")
            self.path.write_text("[widget]\nsize = 17\n")
            self.send("r")
            self.expect("Text size")
            self.send(DOWN + RIGHT + b"q")
            self.expect("Discard unsaved changes?")
            self.send("y")
        self.assertEqual(self.path.read_text(), "[widget]\nsize = 17\n")

    def test_graphics_and_paste(self):
        for var in ("GLIM_NO_IMAGES", "TMUX", "STY"):
            self.env.pop(var, None)
        self.env["TERM"] = "xterm-kitty"
        with self.session("tui"):
            self.expect(b"\033_Ga=T,f=100,C=1")
            self.expect("Firefox")
            self.send(b"\033[200~q \033[201~\t")
            self.expect("Default")
            self.send("q")
            self.expect(b"\033_Ga=d,d=I")
        self.assertNotIn("off", self.server.verbs)

    def test_non_terminal(self):
        result = subprocess.run([BINARY, "tui"], env=self.env, input=b"", capture_output=True, timeout=2)
        self.assertNotEqual(result.returncode, 0)
        self.assertNotIn(ESC, result.stdout)
        self.assertIn(b"glim status", result.stderr)

    def cli(self, *args, success=True):
        result = subprocess.run([BINARY, *args], env=self.env, capture_output=True, text=True, timeout=3)
        self.assertEqual(result.returncode, 0 if success else 1, result.stdout + result.stderr)
        return result.stdout if success else result.stderr

    def test_profile_names(self):
        self.cli("set", "app:writer", "enabled=false")
        text = self.path.read_text()
        self.assertIn("[app:Writer]", text)
        self.assertNotIn("[app:writer]", text)
        self.assertIn("app:Writer   disabled", self.cli("profiles"))
        self.cli("remove", "WRITER")
        self.assertNotIn("[app:Writer]", self.path.read_text())

    def test_new_profiles_inherit_shared_shortcuts(self):
        self.cli("set", "app:Reader", "mode=document")
        with self.session("tui"):
            self.expect("Firefox")
            self.send("aStudio\rs")
            self.expect("Saved Studio")
            self.send("q")
        self.cli("set", "default", "hold=Alt+Q")
        profiles = self.cli("profiles")
        self.assertIn("app:Reader   Alt+Q", profiles)
        self.assertIn("app:Studio   Alt+Q", profiles)

    def test_local_translation_only(self):
        original = self.path.read_text()
        with self.session("tui"):
            self.expect("Firefox")
            self.send("v")
            self.expect("Google Translate")
            self.assertIn(b"On", self.expect("Off: local translation only"))
            self.send((DOWN if LINUX else b"") + RIGHT + b"s")
            self.expect("Saved General")
            self.send("q")
        self.assertEqual(self.path.read_text(), original + "[general]\nonline = false\n")
        self.cli("config", "check")
        with self.session("tui"):
            self.expect("Firefox")
            self.send("v")
            self.expect("Google Translate")
            self.assertIn(b"Off", self.expect("Off: local translation only"))
            self.send("q")
        self.cli("set", "general", "online=true")
        self.assertIn("online = true", self.path.read_text())

    def test_reader_compatibility(self):
        self.server.state.pop("online")
        result = subprocess.run([BINARY, "set", "general", "online=false"], env=self.env,
                                capture_output=True, text=True, timeout=3, check=True)
        self.assertIn("older reader", result.stderr)
        self.assertIn("older reader", self.cli("status"))
        with self.session("tui"):
            self.expect("older reader")
            self.send("q")

    def test_shared_numeric_bounds(self):
        self.cli("set", "widget", "size=26", "width=360", "margin=18", "scale=2")
        with self.session("tui"):
            self.expect("Firefox")
            self.send(b"wj" + RIGHT + b"j" + RIGHT + b"s")
            self.expect("No changes to save")
            self.send(b"j" + RIGHT + b"j" + RIGHT + b"s")
            self.expect("Saved Appearance")
            self.send("q")
        text = self.path.read_text()
        self.assertIn("width = 380", text)
        self.assertIn("margin = 20", text)
        self.assertIn("size = 26", text)
        self.assertIn("scale = 2", text)

    def test_per_app_advance_reading(self):
        self.cli("set", "default", "prefetch=true", success=False)
        self.cli("set", "app:Writer", "interval_ms=199", success=False)
        self.cli("set", "app:Writer", "prefetch=true", "mode=game", "interval_ms=500")
        self.cli("set", "app:Editor", "mode=game")
        active = [line for line in self.cli("profiles").splitlines() if "advance reading:" in line]
        self.assertEqual(len(active), 1)
        self.assertIn("app:Writer", active[0])
        self.assertIn("500 ms", active[0])
        with self.session("tui"):
            self.expect("Firefox")
            self.send(b"\t\033[F\r")
            self.expect("Read in advance")
            self.send(b"\033[F" + RIGHT + b"s")
            self.expect("Saved Writer")
            self.send("q")
        self.assertIn("interval_ms = 520", self.path.read_text())

    def test_legacy_settings_stay_unassigned(self):
        original = "[silver]\nhold=Alt+D\nprefetch=true\n[general]\nonline=false\n"
        self.path.write_text(original)
        self.cli("config", "check")
        self.assertNotIn("Alt+D", self.cli("profiles"))
        self.cli("set", "app:Silver", "mode=game")
        self.assertTrue(self.path.read_text().startswith(original))
        profiles = self.cli("profiles")
        self.assertIn("app:Silver   Alt   + F6", profiles)
        self.assertNotIn("advance reading:", profiles)

    def test_application_eligibility(self):
        self.server.state["apps"] = ["Glim", "writer", "Writer", "Reader", "invalid/name"]
        self.assertEqual(self.cli("apps").casefold().splitlines(), ["reader", "writer"])
        self.cli("set", "app:Glim", "enabled=true", success=False)
        self.cli("set", "app:ult", "enabled=false")
        self.assertIn("default   Ctrl+Shift+K", self.cli("profiles"))

    def test_empty_or_deleted_settings(self):
        for content in ("", "  \n# no settings\n", "[default]\n"):
            self.path.write_text(content)
            self.cli("config", "check", success=False)
            self.cli("set", "general", "online=true", success=False)
            self.assertEqual(self.path.read_text(), content)
        self.path.write_text("[general]\nonline = false\n")
        with self.session("tui"):
            self.expect("Firefox")
            self.send(b"wj" + RIGHT)
            self.expect("Unsaved")
            self.path.unlink()
            self.send("s")
            self.expect("Configuration changed on disk")
            self.send("qy")
        self.assertFalse(self.path.exists())

    def test_generated_defaults(self):
        self.path.unlink()
        self.cli("config", "init")
        self.cli("config", "check")
        text = self.path.read_text()
        self.assertIn("delay_ms = 150", text)
        self.assertIn("interval_ms = 320", text)
        self.assertIn("online = true", text)
        self.assertNotIn("[silver]", text)

    def test_inherited_exclusions(self):
        original = self.path.read_bytes()
        ids = {"com.apple.Passwords", "com.apple.keychainaccess", "com.1password.1password",
               "com.bitwarden.desktop"}
        if sys.platform == "darwin":
            for path in ("/System/Applications/Passwords.app",
                         "/System/Applications/Utilities/Keychain Access.app",
                         "/System/Library/CoreServices/Applications/Keychain Access.app"):
                info = Path(path) / "Contents/Info.plist"
                if info.exists():
                    with info.open("rb") as stream:
                        ids.add(plistlib.load(stream)["CFBundleIdentifier"])
        profiles = self.cli("profiles").casefold()
        for name in ids:
            self.assertIn(f"app:{name}   disabled".casefold(), profiles)
        self.assertIn("app:Bitwarden   disabled", self.cli("profiles"))
        self.cli("remove", "Bitwarden", success=False)
        self.assertEqual(self.path.read_bytes(), original)
        self.cli("set", "app:bitwarden", "mode=document")
        self.assertIn("app:Bitwarden   disabled", self.cli("profiles"))
        self.cli("set", "app:Bitwarden", "enabled=true")
        self.assertIn("app:Bitwarden   Ctrl+Shift+K", self.cli("profiles"))
        self.cli("remove", "Bitwarden")
        self.assertIn("app:Bitwarden   disabled", self.cli("profiles"))
        self.assertNotIn("Bitwarden", self.path.read_text())

    def test_sensitive_profile_confirmation(self):
        original = self.path.read_text()
        with self.session("tui"):
            self.expect("Firefox")
            self.send("\t")
            self.expect("Default")
            self.send(DOWN + b"\r\rs")
            self.expect("Enable 1Password")
            self.assertEqual(self.path.read_text(), original)
            self.send("ns")
            self.expect("Enable 1Password")
            self.send("y")
            self.expect("Saved 1Password")
            self.send("q")
        self.assertIn("[app:1Password]\nenabled = true", self.path.read_text())

    def test_repeated_section(self):
        original = b"[default]\r\nhold=Alt\r\n# keys\r\n[default]\r\nexpand=F6\r\n"
        self.path.write_bytes(original)
        self.cli("set", "default", "expand=F7")
        self.assertEqual(self.path.read_bytes(), original.replace(b"F6", b"F7"))

    def test_remove_only_profile(self):
        self.path.write_text("# my preferences\n[app:Editor]\nenabled=false\n")
        self.cli("remove", "Editor")
        self.cli("config", "check")
        self.assertIn("# my preferences", self.path.read_text())
        self.assertNotIn("[app:Editor]", self.path.read_text())

    def test_terminal_uses_system_colors(self):
        with self.session("tui"):
            self.expect("Firefox")
            self.resize(80, 18)
            self.expect(ESC + b"[2J")
            screen = self.expect("ánh sáng")
            self.assertIn(ESC + b"[7m", screen)
            self.assertNotIn(ESC + b"[38;2;", screen)
            self.assertNotIn(ESC + b"[48;2;", screen)
            self.send("w")
            self.expect(ESC + b"[48;2;23;33;42m")
            self.send("q")

    def test_remove_preserves_mixed_line_endings(self):
        other = b"[app:Reader]\nenabled = false\r\n"
        self.path.write_bytes(b"[app:Writer]\r\nhold=Alt\n" + other)
        self.cli("remove", "Writer")
        self.assertEqual(self.path.read_bytes(), other)

    def test_duplicate_assignments(self):
        original = self.path.read_bytes()
        self.cli("set", "default", "enabled=false", "enabled=true", success=False)
        self.assertEqual(self.path.read_bytes(), original)

    def test_concurrent_saves(self):
        with contextlib.ExitStack() as stack:
            jobs = {}
            for i in range(12):
                name = f"app:Program{i}"
                jobs[name] = stack.enter_context(subprocess.Popen(
                    [BINARY, "set", name, "enabled=false"], env=self.env,
                    stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True))
            saved = []
            for name, proc in jobs.items():
                out, err = proc.communicate(timeout=5)
                if proc.returncode:
                    self.assertRegex(err, "changed on disk|Another process is saving")
                else:
                    self.assertIn("Saved", out)
                    saved.append(name)
        self.assertTrue(saved)
        text = self.path.read_text()
        for name in saved:
            self.assertIn(f"[{name}]", text)

    def test_resize_retains_edits(self):
        with self.session("tui"):
            self.expect("Firefox")
            self.send(b"wj" + RIGHT)
            self.expect("Unsaved")
            self.resize(30, 7)
            self.expect("Resize")
            self.send("q")
            self.expect("Discard unsaved changes?")
            self.send("n")
            self.resize(80, 24)
            self.expect("Unsaved")
            self.send("sq")
            self.expect("Saved Appearance")
        self.assertIn("size = 17", self.path.read_text())


if __name__ == "__main__":
    unittest.main()
