"""Reject an index that has lost attribution or a required lookup alias."""
from pathlib import Path
import sqlite3
import sys

folder = Path(sys.argv[1])
notice = (Path(__file__).resolve().parents[1] / "assets/credits.txt").read_text(encoding="utf-8")
if len(sys.argv) > 2 and (folder / "credits.txt").read_text(encoding="utf-8") != notice:
    sys.exit("Missing or stale packaged credits")
if not (folder / "dict-LICENSE").stat().st_size:
    sys.exit("Missing dictionary license")
db = sqlite3.connect((folder / "english-vi.sqlite").resolve().as_uri() + "?mode=ro", uri=True)
if db.execute("SELECT notice FROM credits").fetchall() != [(notice,)]:
    sys.exit("Missing index credits")
block = notice.split("\n\n", 1)[0].replace("\n", " ")
for key in ("thichhoc", "thichhoc-dict", "thichhoc.com"):
    result = db.execute("SELECT vi FROM senses JOIN forms ON sense=id WHERE word=?", (key,))
    if (block,) not in result.fetchall():
        sys.exit(f"Missing attribution for {key}")
for flag, site in ((2, "wiktionary"), (4, "wikipedia")):
    titles = {row[0] for row in db.execute("SELECT spelling FROM acronyms WHERE evidence & ?", (flag,))}
    sources = {row[0] for row in db.execute("SELECT title FROM wiki_sources WHERE url LIKE ?",
                                          (f"https://en.{site}.org/wiki/%",))}
    if not titles or titles - sources:
        sys.exit(f"Incomplete {site} credits")
db.close()
