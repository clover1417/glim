"""python3 tools/demo.py [BUILD] [discord or bank] on Linux with PySide6, Noto, Xvfb, Openbox, xdotool and FFmpeg."""
from contextlib import ExitStack
import json
import os
from pathlib import Path
import select
import shutil
import subprocess
import sys
import tempfile
import time

from PySide6.QtCore import QPoint, QRect, Qt
from PySide6.QtGui import QColor, QFont, QFontMetricsF, QImageReader, QPainter, QPainterPath, QPixmap
from PySide6.QtWidgets import QApplication, QLabel

ROOT = Path(__file__).resolve().parents[1]
W, H = 880, 584
SENTENCES = ("She deposited cash at the bank yesterday.", "We sat on the bank of the river.")


def page():
    # Only the flattened bitmap reaches the window or its accessibility tree.
    paper = QPixmap(W, H)
    paper.fill(QColor("#fcf7e9"))
    p = QPainter(paper)
    p.setRenderHint(QPainter.Antialiasing)
    p.setPen(Qt.NoPen)
    p.setBrush(QColor("#f6be74"))
    p.drawEllipse(QPoint(710, 360), 48, 48)
    for y, color, peaks in [
        (400, "#c4d9c9", [(118, 338), (262, 384), (420, 318), (599, 381), (802, 328)]),
        (413, "#7eb5ae", [(146, 365), (359, 432), (615, 364), (786, 414)]),
        (449, "#437c79", [(78, 384), (244, 422), (488, 454), (783, 398)]),
    ]:
        path = QPainterPath()
        path.moveTo(0, y)
        for x, top in peaks + [(W, y)]:
            path.cubicTo(x - 65, path.currentPosition().y(), x - 30, top, x, top)
        path.lineTo(W, H)
        path.lineTo(0, H)
        p.fillPath(path, QColor(color))
    water = QPainterPath()
    water.moveTo(458, 440)
    water.cubicTo(380, 466, 810, 463, 612, 502)
    water.cubicTo(506, 523, 306, 533, 451, H)
    water.lineTo(90, H)
    water.cubicTo(150, 490, 770, 491, 515, 469)
    water.cubicTo(455, 464, 375, 458, 458, 440)
    p.fillPath(water, QColor("#cde8dc"))
    for x, y, h in [(18, 525, 190), (66, 506, 140), (116, 532, 110), (168, 485, 63),
                    (731, 494, 84), (789, 481, 109), (832, 487, 165), (872, 506, 129)]:
        pine = QPainterPath()
        for n in range(3):
            pine.moveTo(x, y - h + n * h * .23)
            pine.lineTo(x - h * (.13 + .035*n), y - h * (.47 - .23*n))
            pine.lineTo(x + h * (.13 + .035*n), y - h * (.47 - .23*n))
        pine.setFillRule(Qt.WindingFill)
        p.fillPath(pine, QColor("#235355"))
    p.fillRect(0, 0, W, 64, QColor("#183638"))
    p.setPen(QColor("#d8ede2"))
    font = QFont("Noto Sans")
    font.setPixelSize(18)
    font.setWeight(QFont.DemiBold)
    p.setFont(font)
    p.drawText(44, 40, "Reading practice")
    p.setPen(QColor("#92b9ac"))
    p.drawText(415, 40, "1 / 1")
    font = QFont("Noto Serif")
    font.setPixelSize(33)
    p.setFont(font)
    metrics = QFontMetricsF(font)
    p.setPen(QColor("#192d31"))
    points = []
    for sentence, y in zip(SENTENCES, (113, 253)):
        x = 84
        p.drawText(x, y, sentence)
        left = x + metrics.horizontalAdvance(sentence.split("bank")[0])
        points.append((round(left + metrics.horizontalAdvance("bank") * .5), y - 5))
    p.end()
    return paper, points


def scene(name):
    if name == "bank":
        return (*page(), "bank", ("ngân hàng", "bờ"), (176, 282))
    # docs/discord.png is a picture of a real discord window. "mean" is at this point in it.
    return QPixmap(str(ROOT / "docs/discord.png")), [(290, 438)], "mean", ("xấu tính",), (640, 250)


def stop(process):
    if process.poll() is None:
        process.terminate()
        try:
            process.wait(2)
        except subprocess.TimeoutExpired:
            process.kill()
            process.wait(2)


def record(build, home, name):
    keep = {key: os.environ[key] for key in ("PATH", "LD_LIBRARY_PATH", "XDG_DATA_DIRS") if key in os.environ}
    os.environ.clear()
    os.environ.update(keep, HOME=str(home), XDG_RUNTIME_DIR=str(home), XDG_CONFIG_HOME=str(home / ".config"),
                      LANG="C.UTF-8", XDG_SESSION_TYPE="x11", QT_QPA_PLATFORM="xcb", NO_AT_BRIDGE="1",
                      OMP_THREAD_LIMIT="2", XDG_CURRENT_DESKTOP="Openbox")

    def run(*args):
        return subprocess.check_output(args, text=True, timeout=5).strip()

    with ExitStack() as children:
        def start(*args):
            proc = subprocess.Popen(args, stdout=subprocess.PIPE, text=True, stdin=subprocess.DEVNULL)
            children.callback(stop, proc)
            return proc

        def address(process):
            if select.select([process.stdout], [], [], 5)[0]:
                line = process.stdout.readline().strip()
                if line:
                    return line
            raise RuntimeError(f"Could not start {process.args[0]}")

        # The picture decides how big the screen is, and Qt can only load it once there is a screen.
        width, height = W, H
        if name == "discord":
            image = QImageReader(str(ROOT / "docs/discord.png")).size()
            width, height = image.width(), image.height()
        size = f"{width}x{height}"
        options = subprocess.run(["Xvfb", "-help"], capture_output=True, timeout=4)
        # Xorg 26 can give RandR a different size from the framebuffer.
        crtcs = ["-crtcs", "1@" + size] if b"-crtcs" in options.stderr + options.stdout else []
        server = start("Xvfb", "-displayfd", "1", "-screen", "0", size + "x24", "-nolisten", "tcp", "-r", *crtcs)
        display = ":" + str(int(address(server)))
        os.environ["DISPLAY"] = display
        bus = home / "session.conf"
        bus.write_text('<busconfig><type>session</type><listen>unix:tmpdir=/tmp</listen>'
                       '<auth>EXTERNAL</auth><policy context="default"><allow send_destination="*"/>'
                       '<allow receive_sender="*"/><allow own="*"/></policy></busconfig>')
        os.environ["DBUS_SESSION_BUS_ADDRESS"] = address(start("dbus-daemon", f"--config-file={bus}",
                                                               "--nofork", "--print-address=1"))
        wm = start("openbox", "--sm-disable")
        time.sleep(.5)
        app = QApplication(["Workbook"])
        paper, points, word, answers, origin = scene(name)
        window = QLabel()
        window.setPixmap(paper)
        window.setWindowFlag(Qt.FramelessWindowHint)
        window.setFixedSize(width, height)
        window.showFullScreen()

        def wait(seconds):
            end = time.monotonic() + seconds
            while time.monotonic() < end:
                app.processEvents()
                time.sleep(.008)

        wait(.6)
        if wm.poll() is not None or window.size() != paper.size():
            raise RuntimeError(f"Workbook: {window.size()}, Openbox exit: {wm.poll()}")
        glim = build / "glim"
        run(glim, "set", "general", "online=false")
        if name == "discord":
            run(glim, "set", "widget", "position=above", "size=20", "width=460", "margin=22")
        reader = start(glim, "serve")
        wait(1)

        def check(**fields):
            state = json.loads(run(glim, "status", "--json"))
            for key, expected in dict(pid=reader.pid, online=False, requests=0, **fields).items():
                if state.get(key) != expected:
                    raise RuntimeError(state)
            if fields.get("visible"):
                print(state["word"], state["source"], state["card_ready_ms"], "ms")

        check(enabled=True, offline_model=True, ocr=True)

        def mouse(point):
            if server.poll() is not None:
                raise RuntimeError("Lost private display")
            run("xdotool", "mousemove", *map(str, point))

        def glide(a, b):
            for n in range(1, 25):
                t = n / 24
                mouse(tuple(round(x + (y - x) * t*t*(3 - 2*t)) for x, y in zip(a, b)))
                wait(.024)

        def key(text, down):
            run("xdotool", "keydown" if down else "keyup", text)
            if down:
                keys.append(text)
            else:
                keys.remove(text)
            if name == "discord":
                return
            frame = paper.copy()
            painter = QPainter(frame)
            painter.setRenderHint(QPainter.Antialiasing)
            label = QFont("Noto Sans")
            label.setPixelSize(20)
            label.setBold(True)
            painter.setFont(label)
            for k, held in enumerate(keys):
                box = QRect(W - 154 + k*68, 13, 60, 38)
                painter.setBrush(QColor("#c0f2d6"))
                painter.setPen(Qt.NoPen)
                painter.drawRoundedRect(box, 7, 7)
                painter.setPen(QColor("#153830"))
                painter.drawText(box, Qt.AlignCenter, held)
            painter.end()
            window.setPixmap(frame)
            app.processEvents()

        keys = []
        mouse(origin)
        movie = home / "screen.mkv"
        ffmpeg = ["ffmpeg", "-nostdin", "-v", "error", "-filter_threads", "1"]
        recorder = start(*ffmpeg, "-f", "x11grab", "-framerate", "15", "-draw_mouse", "1",
                         "-video_size", size, "-i", display, "-t", "15" if name == "bank" else "9", "-c:v", "ffv1",
                         "-threads", "1", movie)
        wait(.7)
        previous = origin
        for i, target in enumerate(points):
            glide(previous, target)
            wait(.32)
            key("Alt", True)
            wait(.85)
            check(visible=True, source="screen", word=word, expanded=False)
            wait(1.6 if i else 2.3 if name == "bank" else 3.6)
            if i:
                key("F6", True)
                wait(.9)
                check(visible=True, source="screen", word=word, expanded=True)
                key("F6", False)
                wait(3.35)
            key("Alt", False)
            wait(.36)
            check(visible=False)
            result = json.loads(run(glim, "recent", "--json"))["recent"][0]
            sentence = result["before"] + result["word"] + result["after"]
            if (result["contextual"] != answers[i] or not result["meaning"] or
                    name == "bank" and sentence != SENTENCES[i]):
                raise RuntimeError(result)
            print(result["contextual"], result["meaning"])
            previous = target
        glide(previous, origin)
        if recorder.poll() is not None or recorder.wait(6):
            raise RuntimeError("The recording ended early")
        window.close()
    out = home / "demo.gif"
    subprocess.run([*ffmpeg, "-i", movie, "-filter_complex_threads", "1", "-filter_complex",
                    "split[a][b];[a]palettegen[p];[b][p]paletteuse=dither=none:diff_mode=rectangle",
                    "-loop", "0", out], check=True, timeout=30)
    if out.stat().st_size >= 3_000_000:
        raise RuntimeError("GIF exceeds 3 MB")
    (ROOT / "docs").mkdir(exist_ok=True)
    shutil.copyfile(out, ROOT / f"docs/{name}.gif")


if __name__ == "__main__":
    build = Path(sys.argv[1] if len(sys.argv) > 1 else "build").resolve()
    with tempfile.TemporaryDirectory(prefix="glim-demo-") as temp:
        record(build, Path(temp), sys.argv[2] if len(sys.argv) > 2 else "discord")
