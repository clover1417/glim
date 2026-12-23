"""Build a read-only index of words, inflections and acronyms from the dictionary data."""
import collections
import gzip
import json
import math
from pathlib import Path
import re
import sqlite3
import sys
import tarfile
import tempfile
import unicodedata


def entries(archive):
    overrides = {}
    for item in archive:
        if item.name.endswith("/data/overrides/corrections.jsonl"):
            for row in archive.extractfile(item):
                if row.startswith(b"{"):
                    patch = json.loads(row)
                    overrides.setdefault(patch["id"], {}).update(patch)
    for item in archive:
        if "/dict-en-vi/data/entries/" not in item.name or not item.name.endswith(".jsonl"):
            continue
        for row in archive.extractfile(item):
            if not row.strip():
                continue
            entry = json.loads(row)
            entry.update(overrides.get(entry["id"], {}))
            if entry.get("senses_vi"):
                yield entry


def compounds(senses):
    for sense in senses:
        for part in re.split(r"[;,.()\[\]/]", sense.casefold()):
            words = part.split()
            if len(words) == 2:
                yield (unicodedata.normalize("NFC", " ".join(words)),)


def vocabulary(rows):
    """The words that set each field apart from the others, such as "byte" for computing."""
    total, uses, found = 0, collections.Counter(), {}
    size = collections.Counter()
    for spelling, full, _, _, about, fields, *_ in rows:
        words = {word for word in re.findall(r"[^\W\d_][^\W\d_'’+-]*", f"{full} {about}".casefold())
                 if len(word) > 2 and word != spelling.casefold()}
        total += 1
        uses.update(words)
        for field in filter(None, fields.split(",")):
            size[field] += 1
            found.setdefault(field, collections.Counter()).update(words)
    for field, words in found.items():
        if size[field] < 12:
            continue
        # A word that is in one of fifty explanations or more says nothing about a field.
        weight = {word: n * math.log(total / uses[word]) for word, n in words.items()
                  if n > 1 and uses[word] < total / 50}
        yield field, " ".join(sorted(weight, key=lambda word: (-weight[word], word))[:40])


def build(source, acronyms, target):
    with tempfile.TemporaryDirectory(dir=target.parent) as tmp:
        path = Path(tmp) / target.name
        db = sqlite3.connect(path)
        db.executescript("""
            CREATE TABLE senses (id INTEGER PRIMARY KEY, head TEXT, pos TEXT,
                                 vi TEXT, en TEXT, frequency REAL);
            CREATE TABLE forms (word TEXT, sense INTEGER, exact INTEGER);
            CREATE TABLE compounds (vi TEXT PRIMARY KEY) WITHOUT ROWID;
            CREATE TABLE acronyms (spelling TEXT, expansion TEXT, meaning TEXT, note TEXT, about TEXT,
                                   field TEXT, spread INTEGER, evidence INTEGER, unit INTEGER);
            CREATE TABLE fields (name TEXT, words TEXT);
        """)
        with tarfile.open(source, "r:gz") as archive, db:
            for i, e in enumerate(entries(archive)):
                head = e["headword"].casefold()
                db.executemany("INSERT OR IGNORE INTO compounds VALUES (?)", compounds(e["senses_vi"]))
                forms = {head, *(s.casefold() for s in e.get("inflections", []))}
                db.execute("INSERT INTO senses VALUES (?,?,?,?,?,?)",
                           (i, head, e["pos"], "\n".join(e["senses_vi"]),
                            next(iter(e.get("gloss_en", [])), ""), e.get("freq", 0)))
                db.executemany("INSERT INTO forms VALUES (?,?,?)",
                               ((f, i, f == head) for f in sorted(forms)))
            db.execute("CREATE INDEX lookup ON forms(word)")
            with gzip.open(acronyms, "rt", encoding="utf-8") as lines:
                rows = [line.rstrip("\n").split("\t") for line in lines]
            db.executemany("INSERT INTO acronyms VALUES (?,?,?,?,?,?,?,?,?)", rows)
            db.executemany("INSERT INTO fields VALUES (?,?)", vocabulary(rows))
            db.execute("CREATE INDEX letters ON acronyms(spelling)")
            license_file = next(m for m in archive if m.name.endswith("/dict-en-vi/LICENSE-DATA"))
            (target.parent / "dict-LICENSE").write_bytes(archive.extractfile(license_file).read())
        db.close()
        path.replace(target)


if __name__ == "__main__":
    build(*map(Path, sys.argv[1:]))
