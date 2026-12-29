"""Assemble the flat, unsigned Glim artifact consumed by the package publisher."""
import argparse
import json
from pathlib import Path
import shutil
import tarfile
import tempfile
import zipfile

from release import (ARCHES, LICENSE, NAME, VERSION, audit, check_deb, mac, pacman_package,
                     rpm_package, run, sha, windows)
from sources import inventory


def inputs():
    for arch, deb in ARCHES.items():
        yield f"{NAME}_{deb}.deb"
        yield f"glim-linux-{arch}.tar.xz"
    for arch in ("x64", "arm64"):
        yield f"Glim-Windows-{arch}.zip"
        yield f"glim-{VERSION}-windows-{arch}-setup.exe"
    yield "Glim-macOS-arm64.zip"


def files():
    yield from inputs()
    for arch in ARCHES:
        yield f"{NAME}-{VERSION}-1.{arch}.rpm"
        yield f"{NAME}-{VERSION}-1-{arch}.pkg.tar.zst"
    yield "glim.cdx.json"


def require_files(folder, names):
    expected = set(names)
    difference = expected ^ {p.name for p in folder.iterdir()}
    if difference:
        raise ValueError(f"Missing or extra files: {sorted(difference)}")
    for name in expected:
        path = folder / name
        if path.is_symlink() or not path.is_file() or not path.stat().st_size:
            raise ValueError(f"Invalid download: {name}")


def native(folder, arch):
    deb = ARCHES[arch]
    check_deb(folder, folder / f"{NAME}_{deb}.deb", arch, deb)
    portable = folder / f"glim-linux-{arch}.tar.xz"
    with tempfile.TemporaryDirectory() as tmp:
        work = Path(tmp)
        pkg = pacman_package(folder, work, arch, portable, LICENSE)
        rpm = rpm_package(folder, work, arch, portable, LICENSE)
        # Check both repacks against every file in the desktop-tested tree.
        original = work / "portable"
        original.mkdir()
        run("bsdtar", "-xf", portable, "-C", original)
        for package in (pkg, rpm):
            with tempfile.TemporaryDirectory(dir=work) as target:
                run("bsdtar", "-xf", package, "-C", target)
                for directory in ("opt", "usr"):
                    run("diff", "-qr", "--no-dereference", original / directory, Path(target) / directory)
        shutil.move(rpm, folder / rpm.name)


def libraries(path):
    if path.suffix == ".zip":
        with zipfile.ZipFile(path) as archive:
            manifest, = (n for n in archive.namelist() if n.endswith("/glim/THIRD-PARTY.json"))
            return inventory(json.loads(archive.read(manifest)))
    with tarfile.open(path) as archive:
        return inventory(json.load(archive.extractfile("opt/glim/share/glim/THIRD-PARTY.json")))


def sbom(folder):
    components = []
    for name in inputs():
        if not name.endswith((".zip", ".tar.xz")):
            continue
        for lib in libraries(folder / name):
            ref = name + ":" + lib["name"]
            components.append({
                "type": "library", "bom-ref": ref, "name": lib["name"], "version": lib["version"],
                "externalReferences": [{"type": "distribution", "url": lib["source"]}],
                "properties": [{"name": "glim:archive", "value": name}],
            })
    document = {
        "bomFormat": "CycloneDX", "specVersion": "1.6", "version": 1,
        "metadata": {"component": {"type": "application", "bom-ref": "glim", "name": "glim", "version": VERSION}},
        "components": components,
        "dependencies": [{"ref": "glim", "dependsOn": [lib["bom-ref"] for lib in components]}],
    }
    (folder / "glim.cdx.json").write_text(json.dumps(document, indent=2) + "\n")


def check_tag(tag):
    if tag != f"v{VERSION}":
        raise ValueError(f"Tag must match CMake version v{VERSION}")


def assemble(folder):
    require_files(folder, inputs())
    audit(folder)
    with tempfile.TemporaryDirectory() as tmp:
        windows(folder, Path(tmp))
        mac(folder, Path(tmp))
    for setup in folder.glob("*.exe"):
        with setup.open("rb") as binary:
            if binary.read(2) != b"MZ":
                raise ValueError(f"Invalid setup program: {setup}")
    sbom(folder)
    for arch in ARCHES:
        native(folder, arch)
    require_files(folder, files())
    (folder / "SHA256SUMS").write_text("".join(f"{sha(folder / name)}  {name}\n" for name in sorted(files())))


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    mode = parser.add_mutually_exclusive_group(required=True)
    mode.add_argument("--check-tag")
    mode.add_argument("--tag")
    mode.add_argument("--trial", action="store_true")
    parser.add_argument("folder", type=Path, nargs="?")
    args = parser.parse_args()
    if args.check_tag is not None:
        check_tag(args.check_tag)
    elif args.folder is None:
        parser.error("missing downloads folder")
    else:
        if args.tag:
            check_tag(args.tag)
        assemble(args.folder.resolve())
