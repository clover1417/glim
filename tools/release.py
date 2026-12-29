"""Stage public downloads and signed feeds from tested desktop artifacts."""
import argparse
import email.utils
import gzip
import hashlib
import io
import json
import os
from pathlib import Path
import plistlib
import re
import shutil
import subprocess
import tarfile
import tempfile
import time
import zipfile

NAME = "glim-dictionary"
LICENSE = "GPL-3.0-or-later"
SITE = f"https://github.com/clover1417/{NAME}"
KEY = "7D2EA9B109AA2F88BCB8A5CC8DA9979C3F77576C"
ROOT = Path(__file__).resolve().parents[1]
VERSION = re.search(r"project\(glim VERSION (\d+\.\d+\.\d+) ", (ROOT / "CMakeLists.txt").read_text())[1]
URL = f"{SITE}/releases/download/v{VERSION}"
ARCHES = {"x86_64": "amd64", "aarch64": "arm64"}


def run(*cmd, **opts):
    return subprocess.run(cmd, check=True, **opts)


def sha(path):
    with path.open("rb") as stream:
        return hashlib.file_digest(stream, "sha256").hexdigest()


def sign(path, mode="--detach-sign", suffix=".sig"):
    run("gpg", "--batch", "--local-user", KEY, "--output", str(path) + suffix, mode, path)


def collect(run_id, target, intel):
    api = "repos/{owner}/{repo}/actions"
    run_path = f"{api}/runs/{run_id}"
    info = json.loads(subprocess.check_output(["gh", "api", run_path]))
    if info["conclusion"] != "success" or info["path"] != ".github/workflows/desktops.yml":
        raise ValueError("Expected a successful desktops run")
    head = subprocess.check_output(["git", "rev-parse", "HEAD"], cwd=ROOT, text=True).strip()
    if info["head_sha"] != head:
        raise ValueError(f"Run commit {info['head_sha']} differs from local HEAD {head}")
    data = json.loads(subprocess.check_output(["gh", "api", f"{run_path}/artifacts?per_page=100"]))
    available = {entry["name"]: entry for entry in data["artifacts"]}
    target.mkdir()
    groups = {"Glim-Windows": "Glim-Windows-x64.zip", "Glim-Windows-arm64": "Glim-Windows-arm64.zip",
              "Glim-macOS-ARM64": None, "Glim-macOS-X64": None, "Glim-Linux": None, "Glim-Linux-arm64": None}
    if not intel:
        del groups["Glim-macOS-X64"]
    for name, filename in groups.items():
        artifact = available[name]
        with tempfile.TemporaryDirectory(dir=target) as folder:
            path = Path(folder) / "artifact.zip"
            with path.open("wb") as stream:
                run("gh", "api", f"{api}/artifacts/{artifact['id']}/zip", stdout=stream)
            if artifact["digest"] != "sha256:" + sha(path):
                raise ValueError(f"Artifact digest mismatch: {name}")
            if filename:
                path.rename(target / filename)
            else:
                with zipfile.ZipFile(path) as z:
                    for item in z.namelist():
                        if not re.fullmatch(r"(?:Glim-macOS-(?:arm64|x86_64)\.zip|glim-linux-(?:aarch64|x86_64)\.tar\.xz|glim-dictionary_(?:amd64|arm64)\.deb)", item):
                            raise ValueError(f"Unexpected artifact member: {item}")
                        if (target / item).exists():
                            raise ValueError(f"Duplicate artifact member: {item}")
                        z.extract(item, target)
    print(f"Collected builds from {info['head_sha']}")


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


def check_deb(assets, path, arch, deb):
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
    return text


def debian(assets):
    index = assets / "Packages"
    with index.open("w") as out:
        for arch, deb in ARCHES.items():
            path = assets / f"{NAME}_{deb}.deb"
            text = check_deb(assets, path, arch, deb)
            out.write(f"{text}Filename: ./{path.name}\nSize: {path.stat().st_size}\nSHA256: {sha(path)}\n\n")
    packed = assets / "Packages.gz"
    packed.write_bytes(gzip.compress(index.read_bytes(), mtime=0))
    release = assets / "Release"
    with release.open("w") as out:
        out.write(f"Origin: Glim\nLabel: Glim\nDate: {email.utils.formatdate(usegmt=True)}\n")
        out.write(f"Architectures: {' '.join(ARCHES.values())}\nSHA256:\n")
        for path in (index, packed):
            out.write(f" {sha(path)} {path.stat().st_size} {path.name}\n")
    run("gpg", "--batch", "-u", KEY, "--output", assets / "InRelease", "--clearsign", release)
    run("gpg", "--batch", "-u", KEY, "--output", assets / "Release.gpg", "-abs", release)


def pacman_package(assets, work, arch, archive, license_id):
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
license = {license_id}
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


def pacman(assets, work, arch, archive):
    package = pacman_package(assets, work, arch, archive, LICENSE)
    sign(package)
    repo = f"glim-{arch}"
    run("repo-add", "-q", "-s", "-k", KEY, work / f"{repo}.db.tar.gz", package)
    for ext in ["db", "db.sig", "files", "files.sig"]:
        shutil.copyfile(work / f"{repo}.{ext}", assets / f"{repo}.{ext}")


def rpm_package(assets, work, arch, archive, license_id):
    spec = work / f"{NAME}.spec"
    spec.write_text(f"""%global _rpmformat 4
%global _binary_payload w9.zstdio
%global _build_id_links none
%global __os_install_post %{{nil}}
Name: {NAME}
Version: {VERSION}
Release: 1
Summary: English to Vietnamese screen dictionary
License: {license_id}
URL: {SITE}
Source0: {archive.name}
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
        "--define", "_smp_build_ncpus 3", "--define", "_buildhost glim-dictionary", "--define", f"_topdir {work}",
        "--define", f"_tmppath {work}", "--define", f"_sourcedir {assets}", spec)
    path, = (work / "RPMS" / arch).glob("*.rpm")
    return path


def rpm(assets, work, arch, archive):
    with (work / "glim.asc").open("wb") as out:
        run("gpg", "--armor", "--export", KEY, stdout=out)
    path = rpm_package(assets, work, arch, archive, LICENSE)
    run("rpmsign", "--dbpath", work / "db", "--define", f"_openpgp_sign_id {KEY}", "--addsign", path)
    run("rpmkeys", "--dbpath", work / "db", "--import", work / "glim.asc")
    run("rpmkeys", "--dbpath", work / "db", "--checksig", path)
    shutil.move(path, assets / path.name)


def linux(assets):
    debian(assets)
    for arch in ARCHES:
        archive = assets / f"glim-linux-{arch}.tar.xz"
        with tempfile.TemporaryDirectory() as tmp:
            pacman(assets, Path(tmp), arch, archive)
            rpm(assets, Path(tmp), arch, archive)


def rpm_index(assets, feeds):
    repo = feeds / "rpm"
    repo.mkdir()
    run("createrepo_c", "--quiet", "--general-compress-type", "gz", "--baseurl", URL + "/",
        "--outputdir", repo, assets)
    run("gpg", "--batch", "-u", KEY, "--armor", "--detach-sign", repo / "repodata/repomd.xml")
    raw = f"https://raw.githubusercontent.com/clover1417/{NAME}/main"
    (repo / "glim.repo").write_text(f"""[glim-dictionary]
name=Glim
baseurl=https://clover1417.github.io/{NAME}/rpm/
enabled=1
autorefresh=1
gpgcheck=1
repo_gpgcheck=1
gpgkey={raw}/glim.asc
""")


def windows(assets, feeds):
    manifest = {"version": VERSION, "homepage": SITE, "license": LICENSE,
                "description": "English to Vietnamese screen dictionary", "architecture": {},
                "extract_dir": "Glim", "shortcuts": [["bin\\glimw.exe", "Glim"]],
                "bin": [["bin\\glim.exe", NAME]]}
    for arch, key, machine in [("x64", "64bit", 0x8664), ("arm64", "arm64", 0xaa64)]:
        path = assets / f"Glim-Windows-{arch}.zip"
        with zipfile.ZipFile(path) as z:
            for program in ["glim", "glimw"]:
                binary = z.read(f"Glim/bin/{program}.exe")
                offset = int.from_bytes(binary[60:64], "little")
                if binary[offset:offset+4] != b"PE\0\0" or int.from_bytes(binary[offset+4:offset+6], "little") != machine:
                    raise ValueError(f"{path}: wrong architecture")
        manifest["architecture"][key] = {"url": f"{URL}/{path.name}", "hash": sha(path)}
    (feeds / "bucket").mkdir()
    (feeds / "bucket" / f"{NAME}.json").write_text(json.dumps(manifest, indent=4) + "\n")


def mac(assets, feeds):
    hashes = {}
    for path in sorted(assets.glob("Glim-macOS-*.zip")):
        arch = path.stem.split("-")[-1]
        with zipfile.ZipFile(path) as z:
            info = plistlib.loads(z.read("Glim.app/Contents/Info.plist"))
            if info["CFBundleShortVersionString"] != VERSION:
                raise ValueError(f"{path}: version mismatch")
            with z.open("Glim.app/Contents/MacOS/glim") as binary:
                header = binary.read(8)
            machine = {"arm64": 0x0100000C, "x86_64": 0x01000007}[arch]
            if header[:4] != b"\xcf\xfa\xed\xfe" or int.from_bytes(header[4:], "little") != machine:
                raise ValueError(f"{path}: wrong Mach-O architecture")
        hashes[arch] = sha(path)
    if "x86_64" in hashes:
        arch_line = '  arch arm: "arm64", intel: "x86_64"\n\n'
        digest = f'arm:   "{hashes["arm64"]}",\n         intel: "{hashes["x86_64"]}"'
        suffix, constraint = "#{arch}", ""
    else:
        arch_line, digest = "", f'"{hashes["arm64"]}"'
        suffix, constraint = "arm64", "  depends_on arch: :arm64\n"
    (feeds / "Casks").mkdir()
    (feeds / "Casks" / f"{NAME}.rb").write_text(f"""cask "{NAME}" do
{arch_line}  version "{VERSION}"
  sha256 {digest}

  url "{SITE}/releases/download/v#{{version}}/Glim-macOS-{suffix}.zip"
  name "Glim"
  desc "English to Vietnamese screen dictionary"
  homepage "{SITE}"

{constraint}  depends_on macos: :sonoma

  app "Glim.app"
end
""")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--run", type=int, help="Collect a successful private Actions run into INPUT")
    parser.add_argument("--intel-mac", action="store_true", help="Also require and publish a tested Intel Mac build")
    parser.add_argument("input", type=Path)
    parser.add_argument("output", type=Path)
    args = parser.parse_args()
    os.environ["GNUPGHOME"] = str(Path.home() / ".local/share/glim-package-signing")
    if args.run:
        collect(args.run, args.input, args.intel_mac)
    assets = args.output.resolve() / "assets"
    feeds = assets.parent / "feeds"
    assets.mkdir(parents=True)
    feeds.mkdir()
    run("gpg", "--batch", "--list-secret-keys", KEY, stdout=subprocess.DEVNULL)
    for arch, deb in ARCHES.items():
        for name in [f"glim-linux-{arch}.tar.xz", f"{NAME}_{deb}.deb"]:
            shutil.copyfile(args.input / name, assets / name)
    macs = ("arm64", "x86_64") if args.intel_mac else ("arm64",)
    for system, arches in [("Windows", ("arm64", "x64")), ("macOS", macs)]:
        for arch in arches:
            name = f"Glim-{system}-{arch}.zip"
            shutil.copyfile(args.input / name, assets / name)
    audit(assets)
    windows(assets, feeds)
    mac(assets, feeds)
    linux(assets)
    rpm_index(assets, feeds)
    checksum(assets)
    print(f"Glim v{VERSION}: {assets} and {feeds}")


def checksum(assets):
    sums = assets / "SHA256SUMS"
    sums.write_text("".join(f"{sha(f)}  {f.name}\n" for f in sorted(assets.iterdir())))
    sign(sums)


if __name__ == "__main__":
    main()
