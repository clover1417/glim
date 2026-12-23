"""Exercise the installed CLI contract in a private terminal with a local reader stub."""

import contextlib
import fcntl
import json
import os
from pathlib import Path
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
        server.state = dict(enabled=True, app="Firefox", hold="Alt", expand="F6", backend="Wayland",
                            lookups=2, apps=["Reader", "Writer", "Maps"], recent=[
                                dict(word="light", contextual="ánh sáng", phrase="in the light"),
                                dict(word="bank", contextual="bờ sông", original="ngân hàng",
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
            self.server.state["recent"].insert(0, dict(word="new", contextual="mới"))
            self.server.state["lookups"] += 1
            self.expect("3 lookups")
            self.send(ESC)
            self.expect("mới")
            self.send("/bờ\r")
            self.expect("Find: bờ")
            self.send(b"\033[Z")
            self.expect("Native Wayland")
            self.resize(30, 7)
            self.expect("Resize")
            self.resize(80, 24)
            self.expect("Native Wayland")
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
            self.expect("Silver Palace")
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
            self.assertIn("wayland = false", self.path.read_text())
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
            self.expect("Silver Palace")
            self.send("q")
            self.expect(b"\033_Ga=d,d=I")
        self.assertNotIn("off", self.server.verbs)

    def test_non_terminal(self):
        result = subprocess.run([BINARY, "tui"], env=self.env, input=b"", capture_output=True, timeout=2)
        self.assertNotEqual(result.returncode, 0)
        self.assertNotIn(ESC, result.stdout)
        self.assertIn(b"glim status", result.stderr)


if __name__ == "__main__":
    unittest.main()
