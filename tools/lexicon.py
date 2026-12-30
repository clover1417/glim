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
from urllib.parse import quote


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


def explanations(entry):
    """The meanings in English, and whether each belongs to the Vietnamese one in the same place."""
    vietnamese = re.compile("[ăđơư\u1ea0-\u1ef9]", re.IGNORECASE)
    short, full = entry.get("senses_en", []), entry.get("gloss_en", [])
    if len(short) == len(entry["senses_vi"]) and not any(map(vietnamese.search, short)):
        return short, True
    return full, len(full) == len(entry["senses_vi"]) == 1


def context_index(db):
    """Keep words distinctive of one noun sense in the bilingual compound entries."""
    def options(line):
        clean = re.sub(r"\([^)]*\)", "", line.casefold())
        return {s.strip() for s in re.split("[,;]", clean) if s.strip()}

    ambiguous = {}
    for row, head, vi in db.execute("SELECT id,head,vi FROM senses WHERE pos='n'"):
        labels = [options(line) for line in vi.splitlines()]
        if head.isalpha() and len(labels) > 1:
            ambiguous[head] = row, labels, [collections.Counter() for _ in labels]
    forms = collections.defaultdict(set)
    for name, inflected in db.execute("SELECT head,word FROM forms JOIN senses ON id=sense "
                                      "WHERE NOT exact"):
        forms[name].add(inflected)
    roots = {form: head for head, words in sorted(forms.items()) for form in words}
    uses = collections.Counter()
    total = 0
    for name, vi, en in db.execute("SELECT head,vi,en FROM senses WHERE pos='n' AND paired"):
        for label, gloss in zip(vi.splitlines(), en.splitlines()):
            words = set(re.findall("[a-z]+", (name + " " + gloss).casefold()))
            words.update({roots[w] for w in words if w in roots})
            uses.update(words)
            total += 1
            # A compound or its gloss must name the noun and translate it with exactly one sense.
            for part in words:
                if part not in ambiguous:
                    continue
                _, labels, clues = ambiguous[part]
                translation = " " + re.sub(r"[^\w]+", " ", label.casefold()) + " "
                matches = [i for i, terms in enumerate(labels)
                           if any(f" {term} " in translation for term in terms)]
                if len(matches) == 1:
                    clues[matches[0]].update(words - {part} - forms[part])
    db.execute("ALTER TABLE senses ADD COLUMN cues TEXT")
    for row, _, clues in ambiguous.values():
        if not any(clues):
            continue
        shared = collections.Counter(w for sense in clues for w in sense)
        lines = []
        for sense in clues:
            words = {w for w in sense if shared[w] == 1 and len(w) > 2 and
                     (uses[w] < total / 50 or sense[w] > 1)}
            lines.append(" ".join(sorted(words.union(*(forms[w] for w in words)))))
        db.execute("UPDATE senses SET cues=? WHERE id=?", ("\n".join(lines), row))
    # A precise phrase with a unique paired definition can fill gaps in a different headword.
    db.execute("CREATE TABLE definitions(vi TEXT, pos TEXT, en TEXT, PRIMARY KEY(vi,pos)) WITHOUT ROWID")
    definitions = {}
    for pos, vi, en in db.execute("SELECT pos,vi,en FROM senses WHERE paired"):
        for term, meaning in zip(vi.splitlines(), en.splitlines()):
            if " " in term and not re.search("[,;()]", term):
                key = term, pos
                if definitions.setdefault(key, meaning) != meaning:
                    definitions[key] = None
    db.executemany("INSERT INTO definitions VALUES(?,?,?)",
                   ((vi, pos, en) for (vi, pos), en in definitions.items() if en))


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


def build(source, acronyms, heteronyms, target):
    # The data has one pronunciation for all meanings, which is wrong for these.
    unclear = set(heteronyms.read_text(encoding="utf-8").split("\n"))
    with tempfile.TemporaryDirectory(dir=target.parent) as tmp:
        path = Path(tmp) / target.name
        db = sqlite3.connect(path)
        db.executescript("""
            CREATE TABLE senses (id INTEGER PRIMARY KEY, head TEXT, pos TEXT, sound TEXT, vi TEXT,
                                 en TEXT, paired INTEGER, frequency REAL);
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
                english, paired = explanations(e)
                sound = "" if head in unclear else e.get("pron", "").strip("/").replace("ɹ", "r")
                db.execute("INSERT INTO senses VALUES (?,?,?,?,?,?,?,?)",
                           (i, e["headword"], e["pos"], sound, "\n".join(e["senses_vi"]),
                            "\n".join(english), paired, e.get("freq", 0)))
                db.executemany("INSERT INTO forms VALUES (?,?,?)",
                               ((f, i, f == head) for f in sorted(forms)))
            db.execute("CREATE INDEX lookup ON forms(word)")
            context_index(db)
            with gzip.open(acronyms, "rt", encoding="utf-8") as lines:
                rows = [line.rstrip("\n").split("\t") for line in lines]
            db.executemany("INSERT INTO acronyms VALUES (?,?,?,?,?,?,?,?,?)", rows)
            db.executemany("INSERT INTO fields VALUES (?,?)", vocabulary(rows))
            db.execute("CREATE INDEX letters ON acronyms(spelling)")
            credits = (Path(__file__).resolve().parents[1] / "assets/credits.txt").read_text(encoding="utf-8")
            db.execute("CREATE TABLE wiki_sources (title TEXT, url TEXT PRIMARY KEY) WITHOUT ROWID")
            sources = {(title, "wiktionary") for title in unclear if title}
            for spelling, *_, evidence, unit in rows:
                for flag, site in ((2, "wiktionary"), (4, "wikipedia")):
                    if int(evidence) & flag:
                        sources.add((spelling, site))
            db.executemany("INSERT INTO wiki_sources VALUES (?,?)",
                           ((title, f"https://en.{site}.org/wiki/{quote(title, safe='')}")
                            for title, site in sorted(sources)))
            db.execute("CREATE TABLE credits (notice TEXT NOT NULL)")
            db.execute("INSERT INTO credits VALUES (?)", (credits,))
            # Upstream synthesizes this entry during export, after the JSONL stage.
            notice = credits.split("\n\n", 1)[0].replace("\n", " ")
            db.execute("INSERT INTO senses (id,head,pos,sound,vi,en,paired,frequency) "
                       "VALUES (-1,'thichhoc','','',?,'',0,0)", (notice,))
            db.executemany("INSERT INTO forms VALUES (?,-1,?)",
                           [("thichhoc", 1), ("thichhoc-dict", 0), ("thichhoc.com", 0)])
            license_file = next(m for m in archive if m.name.endswith("/dict-en-vi/LICENSE-DATA"))
            (target.parent / "dict-LICENSE").write_bytes(archive.extractfile(license_file).read())
        db.close()
        path.replace(target)


if __name__ == "__main__":
    build(*map(Path, sys.argv[1:]))
