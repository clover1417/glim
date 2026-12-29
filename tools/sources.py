"""Identify runtime sources from the same package records as the installed libraries."""
import argparse
import json
from pathlib import Path
import re
import subprocess
from urllib.parse import quote


def alpm(records, database, windows):
    # On Windows MSYS2 escapes the epoch separator in database directory names.
    packages = {}
    for path in database.glob("*/desc"):
        desc = path.read_text(encoding="utf-8")
        fields = dict(re.findall(r"^%(\w+)%\n([^\n]+)", desc, re.M))
        packages[fields["NAME"]] = fields
    for row in records.read_text(encoding="utf-8").splitlines():
        name, version = row.split()
        fields = packages[name]
        base = fields.get("BASE", name)
        if fields["VERSION"] != version:
            raise ValueError(f"Package changed during deployment: {name}")
        if windows:
            url = f"https://mirror.msys2.org/mingw/sources/{base}-{version.split(':')[-1]}.src.tar.zst"
        else:
            tag = version.replace(":", "-")
            url = f"https://gitlab.archlinux.org/archlinux/packaging/packages/{base}/-/tree/{tag}"
        yield dict(name=name, version=version, source=url)


def debian(records):
    names = [row.split()[0] for row in records.read_text().splitlines()]
    fmt = r"${binary:Package}\t${Version}\t${source:Package}\t${source:Version}\n"
    data = subprocess.check_output(["dpkg-query", "-W", "-f=" + fmt, *names], text=True)
    for row in data.splitlines():
        name, version, base, release = row.split("\t")
        yield dict(name=name, version=version,
                   source=f"https://sources.debian.org/src/{base}/{quote(release)}/")


def conda(prefix):
    for file in sorted((prefix / "conda-meta").glob("*.json")):
        record = json.loads(file.read_text())
        if not any(f.endswith((".so", ".dylib")) or ".framework/" in f for f in record["files"]):
            continue
        info = Path(record["link"]["source"]) / "info"
        about = json.loads((info / "about.json").read_text())
        extra = about.get("extra", {})
        if extra.get("remote_url") and extra.get("sha"):
            source = extra["remote_url"].removesuffix(".git") + "/tree/" + extra["sha"]
        else:
            # Older conda-build recipes predate the feedstock commit field.
            recipe = (info / "recipe/meta.yaml").read_text()
            section = re.search(r"^source:\s*\n((?:[ \t-].*\n)+)", recipe, re.M)
            link = section and re.search(r"https?://[^\s'\"<>]+", section[1])
            if not link:
                raise ValueError(f"No source in {file.name}")
            source = link[0]
        yield dict(name=record["name"], version=record["version"], source=source,
                   build=record["build"], archive=record["url"], sha256=record["sha256"])


def homebrew(records):
    for row in records.read_text().splitlines():
        name, version, _ = row.split()
        cellar = Path(subprocess.check_output(["brew", "--cellar", name], text=True).strip())
        receipt = json.loads((cellar / version / "INSTALL_RECEIPT.json").read_text())["source"]
        commit = receipt["tap_git_head"]
        formula = Path(receipt["path"])
        path = formula.relative_to(*formula.parts[:formula.parts.index("Formula")])
        yield dict(name=name, version=version,
                   source=f"https://github.com/Homebrew/homebrew-core/blob/{commit}/{path}")


def generate(args):
    if args.system in ("arch", "msys2", "debian"):
        if args.system == "debian":
            yield from debian(args.records)
        else:
            yield from alpm(args.records, args.database, args.system == "msys2")
        yield json.loads(args.leptonica.read_text())
    else:
        if args.system == "conda":
            yield from conda(args.records)
        else:
            yield from homebrew(args.records)
        root = args.kirigami.resolve()
        checkout = subprocess.run(["git", "-C", root, "rev-parse", "--show-toplevel"],
                                  capture_output=True, text=True)
        if checkout.returncode == 0 and Path(checkout.stdout.strip()).resolve() == root:
            commit = subprocess.check_output(["git", "-C", root, "rev-parse", "HEAD"], text=True).strip()
        else:
            # A source tarball has no repository metadata.
            version = re.search(r'\bKF_VERSION\s+"?(\d+\.\d+\.\d+)', (root / "CMakeLists.txt").read_text())
            if not version:
                raise ValueError("Cannot identify the Kirigami source release")
            commit = "v" + version[1]
        yield dict(name="Kirigami", version=commit, source=f"https://github.com/KDE/kirigami/tree/{commit}")


def inventory(items):
    rows = sorted(items, key=lambda item: item["name"])
    if len(rows) < 2 or len({item["name"] for item in rows}) != len(rows):
        raise ValueError("Empty or duplicate runtime package list")
    for item in rows:
        if not item["version"] or not re.fullmatch(r"https?://[^\s{}]+", item["source"]):
            raise ValueError(f"Missing runtime source: {item['name']}")
    return rows


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("system", choices=("arch", "debian", "msys2", "conda", "brew"))
    parser.add_argument("records", type=Path)
    parser.add_argument("output", type=Path)
    parser.add_argument("--database", type=Path, default=Path("/var/lib/pacman/local"))
    parser.add_argument("--leptonica", type=Path)
    parser.add_argument("--kirigami", type=Path)
    args = parser.parse_args()
    args.output.write_text(json.dumps(inventory(generate(args)), indent=2) + "\n", encoding="utf-8")
