import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile


with tempfile.TemporaryDirectory() as folder:
    home = Path(folder)
    binary = home / "Glim 100% build"
    shutil.copy2(sys.argv[1], binary)
    config = home / ".config"
    entry = config / "autostart/glim.desktop"
    hook = config / "systemd/user/hyprland-session.target.d/glim.conf"
    env = dict(os.environ, HOME=folder, XDG_CONFIG_HOME=str(config), XDG_RUNTIME_DIR=folder)

    def startup(*args, ok=True):
        result = subprocess.run([binary, "startup", *args], env=env, text=True, capture_output=True)
        assert (result.returncode == 0) == ok, result
        return result.stdout.strip()

    assert startup() == "off" and not entry.exists()
    assert startup("on") == startup("on") == startup() == "on"
    assert f'Exec="{str(binary).replace("%", "%%")}" serve' in entry.read_text()
    entry.write_text(entry.read_text() + "Hidden=true\n")
    assert startup() == "off"
    assert startup("on") == "on"
    # An update keeps the path, but a second copy must not claim this install's entry.
    original = binary
    binary = home / "Glim second copy"
    shutil.copy2(original, binary)
    assert startup() == startup("off") == "off" and entry.exists()
    binary = original
    shutil.copy2(sys.argv[1], binary)
    assert startup() == "on"
    assert startup("off") == startup("off") == startup() == "off"
    assert not entry.exists() and not hook.exists()
    entry.write_text("[Desktop Entry]\nType=Application\nExec=/bin/true\n")
    assert startup() == startup("off") == "off"
    startup("on", ok=False)
    assert "Exec=/bin/true" in entry.read_text()
    entry.unlink()
    entry.mkdir()
    startup("on", ok=False)
    assert startup() == "off"
    assert not (home / "glim.sock").exists()
    assert not (config / "glim/glim.conf").exists()
