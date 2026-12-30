"""Check the desktop builds and repack the Linux archives."""
import gzip
import hashlib
import io
from pathlib import Path
import plistlib
import re
import subprocess
import tarfile
import time
import zipfile

NAME = "glim-dict"
OLD_NAME = "glim-dictionary"
LICENSE = "GPL-3.0-or-later"
SITE = "https://github.com/clover1417/glim"
ROOT = Path(__file__).resolve().parents[1]
VERSION = re.search(r"project\(glim VERSION (\d+\.\d+\.\d+) ", (ROOT / "CMakeLists.txt").read_text())[1]
ARCHES = {"x86_64": "amd64", "aarch64": "arm64"}
WINDOWS = {"x64": 0x8664, "arm64": 0xaa64}
MACOS = {"arm64": 0x0100000C, "x86_64": 0x01000007}


def run(*cmd, **opts):
    subprocess.run(cmd, check=True, **opts)


def sha(path):
    with path.open("rb") as stream:
        return hashlib.file_digest(stream, "sha256").hexdigest()


def audit(assets):
    for path in assets.iterdir():
        if path.suffix == ".zip":
            with zipfile.ZipFile(path) as archive:
                if bad := archive.testzip():
                    raise ValueError(f"{path}: corrupted file {bad}")
                files = archive.namelist()
        elif path.name.endswith(".tar.xz"):
            with tarfile.open(path) as archive:
                files = archive.getnames()
                header = archive.extractfile("opt/glim/bin/glim").read(20)
                arch = path.name.removeprefix("glim-linux-").removesuffix(".tar.xz")
                machine = {"x86_64": 62, "aarch64": 183}[arch]
                if header[:6] != b"\x7fELF\x02\x01" or int.from_bytes(header[18:20], "little") != machine:
                    raise ValueError(f"{path}: wrong ELF architecture")
        else:
            continue
        if not any(f.endswith("/glim/NOTICE.md") for f in files):
            raise ValueError(f"{path}: no notices")
        for name in files:
            item = Path(name)
            if (item.is_absolute() or set(item.parts) & {".git", ".github", "..", "src"} or
                    item.suffix.lower() in {".cpp", ".mm", ".h", ".pdb", ".py", ".key"} or
                    item.name in {"CMakeCache.txt", "CMakeLists.txt", "pointer.js", "focus.js"} or
                    item.name.lower().startswith(("glim-test-", "libjbig", "liblzo"))):
                raise ValueError(f"{path}: unexpected {name}")


def check_deb(assets, arch):
    deb = ARCHES[arch]
    path = assets / f"{NAME}_{deb}.deb"
    fields = subprocess.check_output(["ar", "p", path, "control.tar.gz"])
    with tarfile.open(fileobj=io.BytesIO(fields)) as control:
        text = control.extractfile("control").read().decode()
    for field in [f"Version: {VERSION}", f"Package: {NAME}", f"Architecture: {deb}"]:
        if field not in text.splitlines():
            raise ValueError(f"{path}: expected {field}")
    with subprocess.Popen(["ar", "p", path, "data.tar.xz"], stdout=subprocess.PIPE) as process:
        digest = hashlib.file_digest(process.stdout, "sha256").hexdigest()
    if process.returncode or digest != sha(assets / f"glim-linux-{arch}.tar.xz"):
        raise ValueError(f"{path}: payload differs from tested archive")


def pacman_package(assets, work, arch, archive):
    # Preserve the upstream payload and its modes without running cross-architecture strip tools.
    info = work / ".PKGINFO"
    with tarfile.open(archive) as source:
        size = sum(f.size for f in source)
    info.write_text(f"""pkgname = {NAME}
pkgbase = {NAME}
pkgver = {VERSION}-1
pkgdesc = English to Vietnamese screen dictionary
url = {SITE}
builddate = {int(time.time())}
packager = Glim <205713029+clover1417@users.noreply.github.com>
size = {size}
arch = {arch}
license = {LICENSE}
replaces = {OLD_NAME}
conflict = {OLD_NAME}
provides = {OLD_NAME}={VERSION}
""")
    files = [".PKGINFO", "@" + str(archive)]
    tree = subprocess.check_output(["bsdtar", "-cf", "-", "--format=mtree",
                                    "--options=!all,use-set,type,uid,gid,mode,time,size,sha256,link",
                                    "--uid", "0", "--gid", "0", *files], cwd=work)
    (work / ".MTREE").write_bytes(gzip.compress(tree, mtime=0))
    package = assets / f"{NAME}-{VERSION}-1-{arch}.pkg.tar.zst"
    run("bsdtar", "--zstd", "-cf", package, "--uid", "0", "--gid", "0",
        ".MTREE", *files, cwd=work)
    return package


def rpm_package(assets, work, arch, archive):
    spec = work / f"{NAME}.spec"
    spec.write_text(f"""%global _rpmformat 4
%global _binary_payload w9.zstdio
%global _build_id_links none
%global __os_install_post %{{nil}}
Name: {NAME}
Version: {VERSION}
Release: 1
Summary: English to Vietnamese screen dictionary
License: {LICENSE}
URL: {SITE}
Source0: {archive.name}
Provides: {OLD_NAME} = {VERSION}
Obsoletes: {OLD_NAME} < 0.4.1
AutoReqProv: no
%description
Hold Alt over a word to look it up in Vietnamese.
%install
mkdir -p "%{{buildroot}}"
tar -xJf "%{{SOURCE0}}" -C "%{{buildroot}}"
%files
/opt/glim
/usr/bin/{NAME}
/usr/share/applications/glim.desktop
/usr/share/icons/hicolor/*/apps/glim*.svg
""")
    run("rpmbuild", "-bb", "--nodeps", "--quiet", "--target", arch, "--dbpath", work / "db",
        "--define", "_smp_build_ncpus 3", "--define", f"_buildhost {NAME}", "--define", f"_topdir {work}",
        "--define", f"_tmppath {work}", "--define", f"_sourcedir {assets}", spec)
    path, = (work / "RPMS" / arch).glob("*.rpm")
    return path


def check_windows(assets):
    for arch, machine in WINDOWS.items():
        path = assets / f"Glim-Windows-{arch}.zip"
        with zipfile.ZipFile(path) as z:
            for program in ["glim", "glimw"]:
                binary = z.read(f"Glim/bin/{program}.exe")
                offset = int.from_bytes(binary[60:64], "little")
                if binary[offset:offset+4] != b"PE\0\0" or int.from_bytes(binary[offset+4:offset+6], "little") != machine:
                    raise ValueError(f"{path}: wrong architecture")


def check_mac(assets):
    for arch, machine in MACOS.items():
        path = assets / f"Glim-macOS-{arch}.zip"
        with zipfile.ZipFile(path) as z:
            info = plistlib.loads(z.read("Glim.app/Contents/Info.plist"))
            if info["CFBundleShortVersionString"] != VERSION:
                raise ValueError(f"{path}: version mismatch")
            with z.open("Glim.app/Contents/MacOS/glim") as binary:
                header = binary.read(8)
            if header[:4] != b"\xcf\xfa\xed\xfe" or int.from_bytes(header[4:], "little") != machine:
                raise ValueError(f"{path}: wrong Mach-O architecture")
