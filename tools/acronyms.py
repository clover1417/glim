"""Collect acronyms for assets/acronyms.tsv.gz from Wiktionary and Wikidata.

Usage: acronyms.py CACHE OUTPUT

Wiktionary gives the full form and the field of each sense. Wikipedia knows further
abbreviations and which subject each of them leads to. Wikidata gives the Vietnamese name, a
short explanation and the number of Wikipedias that describe the subject, which tells how
common it is. They ask for a slow pace, so the first run takes over an hour. The answers stay
in CACHE.
"""
import collections
import gzip
import html
import itertools
import json
from pathlib import Path
import re
import string
import sys
import time
import urllib.error
import urllib.parse
import urllib.request

CATEGORIES = ("English_initialisms", "English_acronyms", "English_abbreviations")
REDIRECTS = ("Redirects_from_initialisms", "Redirects_from_acronyms", "Redirects_from_abbreviations")
FULL_FORM = re.compile(r"(init(ial|ialism)?|abbr(ev|eviat(ion|ed))?|acronym|short|short form|ellipsis|"
                       r"clipping|contraction|syllabic abbreviation)( form)? ?(of|for)$")
DROPPED = {"senseid", "sid", "anchor", "c", "cln", "cat", "topics", "top", "rfex", "rfdef", "defdate",
           "ref", "gloss", "gl", "q", "qual", "qualifier", "i", "ng", "n-g", "non-gloss",
           "non-gloss definition", "lb", "lbl", "label", "sense", "s", "a", "accent", "attention"}
GRAMMAR = set("""uncountable countable transitive intransitive attributive attributively plural singular
    informal formal slang initialism acronym abbreviation often usually sometimes chiefly by extension
    also especially in or and _ now proper noun with the of originally ambitransitive""".split())
UNUSED = {"obsolete", "archaic", "dated", "rare", "historical", "nonce word", "nonstandard", "proscribed",
          "offensive", "ethnic slur", "racial slur"}


def fetch(url, data=None, **headers):
    """The JSON behind an address, or None if the server gave up on the question."""
    request = urllib.request.Request(url, data, {
        "User-Agent": "glim-lexicon-builder/1.0", "Accept-Encoding": "gzip", **headers})
    pause = 15
    while True:
        started = time.monotonic()
        try:
            with urllib.request.urlopen(request, timeout=70) as answer:
                body = answer.read()
            result = json.loads(gzip.decompress(body) if body[:2] == b"\x1f\x8b" else body)
            if "error" not in result:
                # Rest as long as the server worked.
                time.sleep(max(1, time.monotonic() - started))
                return result
        except urllib.error.HTTPError as error:
            if error.code == 500:
                time.sleep(pause)
                return None
            pause = max(pause, int(error.headers.get("Retry-After") or 0))
        except OSError:
            pass
        except ValueError:  # An answer that breaks off when the time is up.
            time.sleep(pause)
            return None
        time.sleep(pause)
        pause = min(pause * 2, 300)


def ask(site, **query):
    url = f"https://en.{site}.org/w/api.php?" + urllib.parse.urlencode(
        {"action": "query", "format": "json", "formatversion": 2, "maxlag": 5, **query})
    while (answer := fetch(url)) is None:
        pass
    return answer


def select(query):
    data = fetch("https://query.wikidata.org/sparql", urllib.parse.urlencode({"query": query}).encode(),
                 Accept="application/sparql-results+json")
    return data and [{key: cell["value"] for key, cell in row.items()} for row in data["results"]["bindings"]]


def saved(file):
    """The rows of a cache file. An interrupted run can leave its last row incomplete."""
    if file.exists():
        for row in file.read_text(encoding="utf-8").split("\n")[:-1]:
            yield json.loads(row)


def pages(cache):
    seen = set()
    for category in CATEGORIES:
        file = cache / f"{category}.jsonl"
        if not file.exists():
            part = file.with_suffix(".part")
            with open(part, "w", encoding="utf-8") as out:
                more = {}
                while more is not None:
                    data = ask("wiktionary", generator="categorymembers", gcmtitle="Category:" + category,
                               gcmlimit=50, gcmnamespace=0, prop="revisions", rvprop="content",
                               rvslots="main", **more)
                    for page in data.get("query", {}).get("pages", []):
                        if "revisions" in page:
                            text = page["revisions"][0]["slots"]["main"]["content"]
                            out.write(json.dumps([page["title"], text], ensure_ascii=False) + "\n")
                    more = data.get("continue")
            part.rename(file)
        for title, page in saved(file):
            if title not in seen:
                seen.add(title)
                yield title, page


def split(template):
    """The name and parameters of a template, without cutting the ones inside it."""
    parts, depth, start = [], 0, 0
    for match in re.finditer(r"\{\{|\}\}|\[\[|\]\]|\|", template):
        token = match[0]
        if token in ("{{", "[["):
            depth += 1
        elif token in ("}}", "]]"):
            depth -= 1
        elif not depth:
            parts.append(template[start:match.start()])
            start = match.end()
    parts.append(template[start:])
    named = {}
    plain = []
    for part in parts[1:]:
        key = re.match(r"\s*([a-z]\w*)\s*=", part)
        if key:
            named[key[1]] = part[key.end():]
        else:
            plain.append(re.sub(r"^\s*\d+\s*=", "", part))
    return parts[0].strip(), plain, named


def templates(text):
    """Outermost templates as (start, end, inner text)."""
    depth, start = 0, 0
    for match in re.finditer(r"\{\{|\}\}", text):
        if match[0] == "{{":
            if not depth:
                start = match.start()
            depth += 1
        elif depth:
            depth -= 1
            if not depth:
                yield start, match.end(), text[start + 2:match.start()]


def expand(inner):
    name, plain, _ = split(inner)
    low = name.casefold()
    if low in DROPPED or low.startswith(("r:", "quote", "ux", "rq:")):
        return ""
    if low == "u" and plain:
        return clean(plain[0])[:1].upper() + clean(plain[0])[1:]
    if low in ("ndash", "mdash", "-"):
        return "-"
    if low == ",":
        return ","
    if low in ("l", "ll", "link", "m", "mention") and len(plain) > 1:
        return clean(plain[2] if len(plain) > 2 and plain[2] else plain[1])
    if low == "place":
        of = next((re.search(r"@[^:]* of:(.*)", part) for part in plain if "@" in part), None)
        return clean(of[1]) if of else ""
    return clean(plain[-1]) if plain else ""


def clean(text):
    text = re.sub(r"<!--.*?-->|<ref[^>]*/>|<ref.*?</ref>|<[^>]*>", "", text, flags=re.S)
    for start, end, inner in reversed(list(templates(text))):
        text = text[:start] + expand(inner) + text[end:]
    text = re.sub(r"\[\[(?:[^|\]]*\|)?([^\]]*)\]\]", r"\1", text)
    text = re.sub(r"^:?w:(?:[^|]*\|)?", "", text.strip())
    return " ".join(html.unescape(re.sub(r"'{2,}", "", text)).split())


def initials_fit(short, full):
    """Whether a name spells the acronym out, like "Bachelor of Medicine" for BM. Only short words
    such as "of" can be left out, so HR is no "human resource management"."""
    letters = [c for c in short.casefold() if c.isalpha()]
    words = re.findall(r"[^\W\d_]\w*", full)
    at = 0
    for word in words:
        if at < len(letters) and letters[at] == word[0].casefold():
            at += 1
        elif len(word) > 3 or not word.islower():
            return False
    return len(letters) > 1 and at == len(letters) and words[0][0].casefold() == letters[0]


def senses(title, page):
    english = re.search(r"==English==\n(.*?)(?=\n==[^=]|\Z)", page, re.S)
    for line in (english[1] if english else "").split("\n"):
        if not re.match(r"#+ ", line):
            continue
        line = line.lstrip("# ")
        fields, full = [], ""
        for _, _, inner in templates(line):
            name, plain, _ = split(inner)
            if name in ("lb", "lbl", "label"):
                fields += [clean(p).casefold() for p in plain[1:]]
            elif FULL_FORM.match(name.casefold()) and len(plain) > 1 and not full:
                full = clean(plain[2] if len(plain) > 2 and plain[2] else plain[1])
            elif name == "place" and not full:
                full = expand(inner)
        if not full:
            plain = re.split(r"[.;:(]", clean(line))[0].strip()
            articled = plain.casefold().startswith(("a ", "an ", "the "))
            full = plain if not articled and initials_fit(title, plain) else ""
        if UNUSED & set(fields):
            continue
        # A comma without a space separates several full forms.
        for form in re.split(r",(?=\S)", full):
            form = form.strip(" .,;")
            if form and form.casefold() != title.casefold() and len(form) <= 90:
                yield form, [f for f in fields if f and f not in GRAMMAR]


FIXED = 'hint:Query hint:optimizer "None".'


def halved(query, values):
    """Rows of a query over many values. A query that takes too long is asked in halves."""
    rows = select(query(values))
    if rows is not None:
        return rows
    if len(values) == 1:
        return []
    half = len(values) // 2
    return halved(query, values[:half]) + halved(query, values[half:])


def gather(file, wanted, size, answers):
    """Everything known about the wanted keys. New answers are kept in the file."""
    known = dict(saved(file))
    missing = sorted(set(wanted) - known.keys())
    with open(file, "a", encoding="utf-8") as out:
        for i in range(0, len(missing), size):
            part = missing[i:i + size]
            found = answers(part)
            for key in part:
                known[key] = found[key]
                out.write(json.dumps([key, found[key]], ensure_ascii=False) + "\n")
            out.flush()
            print(f"{file.stem} {i + len(part)}/{len(missing)}", file=sys.stderr, flush=True)
    return known


def names(texts):
    """The subjects with these names or aliases: item, number of Wikipedias, English name and the
    name for all languages, which Wikidata tags "mul"."""
    rows = halved(lambda part: f"""SELECT * WHERE {{ {FIXED}
        {{ SELECT ?text ?item WHERE {{ {FIXED}
           VALUES ?text {{ {" ".join(json.dumps(t, ensure_ascii=False) + tag for t in part for tag in ("@en", "@mul"))} }}
           {{ ?item rdfs:label ?text }} UNION {{ ?item skos:altLabel ?text }} }} }}
        ?item wikibase:sitelinks ?spread. FILTER(?spread > 2)
        OPTIONAL {{ ?item rdfs:label ?name. FILTER(lang(?name) = "en") }}
        OPTIONAL {{ ?item rdfs:label ?shared. FILTER(lang(?shared) = "mul") }} }}""", texts)
    found = {text: {} for text in texts}
    for row in rows:
        item, shared = row["item"].rsplit("/")[-1], row.get("shared", "")
        if name := row.get("name", shared):
            found[row["text"]][item] = [item, int(row["spread"]), name, shared]
    return {text: list(items.values()) for text, items in found.items()}


def abbreviations(cache):
    """The short titles that lead to a longer one on Wikipedia, such as PhD, where editors have
    marked them as abbreviations."""
    found = set()
    for category in REDIRECTS:
        file = cache / f"{category}.jsonl"
        if not file.exists():
            titles, more = [], {}
            while more is not None:
                data = ask("wikipedia", list="categorymembers", cmtitle="Category:" + category,
                           cmlimit=500, cmnamespace=0, cmprop="title", **more)
                titles += [page["title"] for page in data["query"]["categorymembers"]]
                more = data.get("continue")
            file.write_text("".join(json.dumps(title, ensure_ascii=False) + "\n" for title in titles),
                            encoding="utf-8")
        found |= {title for title in saved(file) if usable(title) and sum(c.isupper() for c in title) > 1}
    return found


def aliases(items):
    """The other English names of each item."""
    found = {item: [] for item in items}
    for row in halved(lambda part: f"""SELECT * WHERE {{ {FIXED} VALUES ?item {{ {" ".join("wd:" + i for i in part)} }}
        ?item skos:altLabel ?text. FILTER(lang(?text) = "en" || lang(?text) = "mul") }}""", items):
        found[row["item"].rsplit("/")[-1]].append(row["text"])
    return {item: sorted(set(texts)) for item, texts in found.items()}


def details(items):
    """The Vietnamese name, Vietnamese explanation and English explanation of each item."""
    found = {item: ["", "", ""] for item in items}
    for row in halved(lambda part: f"""SELECT * WHERE {{ {FIXED} VALUES ?item {{ {" ".join("wd:" + i for i in part)} }}
        OPTIONAL {{ ?item rdfs:label ?name. FILTER(lang(?name) = "vi") }}
        OPTIONAL {{ ?item schema:description ?note. FILTER(lang(?note) = "vi") }}
        OPTIONAL {{ ?item schema:description ?about. FILTER(lang(?about) = "en") }} }}""", items):
        found[row["item"].rsplit("/")[-1]] = [row.get(key, "") for key in ("name", "note", "about")]
    unnamed = [item for item, about in found.items() if not about[0]]
    for row in unnamed and halved(lambda part: f"""SELECT * WHERE {{ {FIXED} VALUES ?item {{ {" ".join("wd:" + i for i in part)} }}
        ?page schema:about ?item; schema:isPartOf <https://vi.wikipedia.org/>; schema:name ?name. }}""", unnamed):
        found[row["item"].rsplit("/")[-1]][0] = row["name"]
    return found


def units():
    """Unit symbols: symbol, item, number of Wikipedias, English name."""
    return [[row["text"], row["item"].rsplit("/")[-1], int(row["spread"]), row["name"]]
            for row in select(f"""SELECT * WHERE {{ {FIXED} ?item wdt:P5061 ?text.
                ?item wikibase:sitelinks ?spread. FILTER(?spread > 3)
                ?item rdfs:label ?name. FILTER(lang(?name) = "en") }}""")]


def articles(titles):
    """The item each English Wikipedia title leads to, with redirects followed."""
    data = ask("wikipedia", redirects=1, titles="|".join(titles), prop="pageprops",
               ppprop="wikibase_item|disambiguation")["query"]
    renamed = {m["from"]: m["to"] for m in data.get("normalized", [])}
    # A redirect to one section of an article is about something else.
    moved = {m["from"]: "" if "tofragment" in m else m["to"] for m in data.get("redirects", [])}
    items = {page["title"]: page.get("pageprops", {}) for page in data.get("pages", [])}
    found = {}
    for title in titles:
        name = renamed.get(title, title)
        about = items.get(moved.get(name, name), {})
        found[title] = "" if "disambiguation" in about else about.get("wikibase_item", "")
    return found


def plain(text):
    return re.sub(r"[^a-z0-9]+", " ", text.casefold()).strip()


def letters(text):
    return "".join(c for c in text.casefold() if c.isalnum())


def usable(title):
    return " " not in title and sum(c.isalpha() for c in title) > 1 and len(title) <= 12


def titled(text):
    return text[:1].upper() + text[1:]


def build(cache):
    """Rows of spelling, full form, Vietnamese name, explanation in both languages, fields,
    number of Wikipedias, evidence and whether it is a unit. The evidence adds up: 1 if Wikidata
    uses these letters, 2 if Wiktionary does, 4 if they lead to this article on Wikipedia."""
    found = collections.defaultdict(list)
    for spelling, page in pages(cache):
        if usable(spelling):
            found[spelling] += senses(spelling, page)
    combinations = (map("".join, itertools.product(string.ascii_uppercase, repeat=n)) for n in (2, 3))
    marked = abbreviations(cache)
    for spelling in itertools.chain(*combinations, sorted(marked)):
        found[spelling] += []
    named = gather(cache / "names.jsonl", {*found, *(full for entries in found.values() for full, _ in entries)},
                   700, names)
    items = {about[0] for abouts in named.values() for about in abouts if about[1] >= 8}
    about = gather(cache / "details.jsonl", items, 500, details)
    for abouts in named.values():
        abouts[:] = [a for a in abouts if not about.get(a[0], ("", "", ""))[2].startswith("Wikimedia")]

    def called(spelling):
        """Whether something common is only known by these letters."""
        return any(plain(name) == plain(spelling) and spread >= 8 for _, spread, name, _ in named[spelling])

    def common(spelling, entries):
        spreads = [spread for text in (spelling, *(full for full, _ in entries)) for _, spread, *_ in named[text]]
        return len(spreads) > 1 and max(spreads) >= 15

    # A subject known by its acronym, such as JSON, has no item under its full form. And where
    # the letters themselves lead on Wikipedia tells which of several senses is the usual one.
    titles = {titled(full) for spelling, entries in found.items() if called(spelling)
              for full, _ in entries if not named[full]}
    titles |= {titled(spelling) for spelling, entries in found.items() if common(spelling, entries)}
    titles |= {spelling for spelling in marked if any(about[1] >= 8 for about in named[spelling])}
    linked = gather(cache / "articles.jsonl", {t for t in titles if not re.search(r"[\[\]{}|#<>_]", t)},
                    50, articles)

    def stands_for(spelling, name, shared, others):
        """The full form that a subject gives to these letters, or None."""
        if letters(name) == letters(spelling) or not initials_fit(spelling, name):
            fitting = [other for other in others if initials_fit(spelling, other)]
            if fitting:
                return max(fitting, key=len)
            if letters(name) == letters(spelling):
                return ""
            return name if letters(shared) == letters(spelling) else None
        return name

    unclear = {about[0] for spelling in found for about in named[spelling]
               if about[1] >= 8 and not initials_fit(spelling, about[2])}
    other = gather(cache / "aliases.jsonl", unclear, 500, aliases)

    rows = []
    for spelling, entries in found.items():
        called_so = {item: (spread, name, shared) for item, spread, name, shared in named[spelling]}
        chosen = {}
        for full, fields in entries:
            exact = [about for about in named[full] if plain(about[2]) == plain(full)]
            item, spread = max((about[:2] for about in exact or named[full]), key=lambda a: a[1], default=("", 0))
            if not item and (subject := linked.get(titled(full))) in called_so:
                item, spread = subject, called_so[subject][0]
            row = chosen.setdefault(item or plain(full), [spelling, full, item, spread, 2 + (item in called_so), 0, []])
            # Of several forms, the name of the subject itself reads best.
            if item and exact and plain(row[1]) != plain(full):
                row[1] = full
            row[-1] += fields
        for item, (spread, name, shared) in called_so.items():
            if item not in chosen and spread >= 8:
                full = stands_for(spelling, name, shared, other.get(item, ()))
                if full is None and spelling in marked and linked.get(titled(spelling)) == item:
                    full = name
                if full is not None:
                    chosen[item] = [spelling, full, item, spread, 1, 0, []]
        if row := chosen.get(linked.get(titled(spelling), "") or None):
            row[4] += 4
        rows += sorted(chosen.values(), key=lambda row: -row[3])[:40]
    file = cache / "units.jsonl"
    if not file.exists():
        file.write_text("".join(json.dumps(row, ensure_ascii=False) + "\n" for row in units()), encoding="utf-8")
    best = {}
    for symbol, item, spread, name in saved(file):
        if " " not in symbol and len(symbol) <= 8 and plain(name) != plain(symbol):
            best.setdefault((symbol, item), [symbol, name, item, spread, 1, 1, []])
    rows += best.values()

    about |= gather(cache / "details.jsonl", {row[2] for row in rows if row[2]}, 500, details)
    for spelling, full, item, spread, known, unit, fields in rows:
        name, note, english = about.get(item, ("", "", ""))
        # A subject that is only called by its letters says nothing without an explanation.
        if not full and not note and not english:
            continue
        if note.startswith(("trang định hướng", "bài viết danh sách")):
            note = ""
        yield [spelling, full, re.sub(r"\s*\([^)]*\)$", "", name), note, english,
               ",".join(dict.fromkeys(fields)), spread, known, unit]


if __name__ == "__main__":
    cache, target = map(Path, sys.argv[1:])
    rows = sorted(build(cache), key=lambda row: (row[0], -row[6], row[1]))
    text = "".join("\t".join(" ".join(str(cell).split()) for cell in row) + "\n" for row in rows)
    # Without a time and a name the same data gives the same file.
    target.write_bytes(gzip.compress(text.encode(), 9, mtime=0))
    print(f"{len({row[0] for row in rows})} acronyms, {len(rows)} senses, {target.stat().st_size} bytes")
