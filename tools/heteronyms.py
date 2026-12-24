"""Collect assets/heteronyms.txt from Wiktionary: words that sound different in another meaning.

Usage: heteronyms.py OUTPUT
"""
from pathlib import Path
import sys

from acronyms import ask


def heteronyms():
    more = {}
    while True:
        answer = ask("wiktionary", list="categorymembers", cmtitle="Category:English heteronyms",
                     cmlimit=500, cmnamespace=0, **more)
        yield from (page["title"].casefold() for page in answer["query"]["categorymembers"])
        if "continue" not in answer:
            return
        more = answer["continue"]


if __name__ == "__main__":
    Path(sys.argv[1]).write_text("\n".join(sorted(set(heteronyms()))) + "\n", encoding="utf-8")
