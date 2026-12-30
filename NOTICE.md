# Glim: language data and runtime libraries

Glim itself is under the [GNU General Public License](LICENSE), version 3 or later. This page is about
the work of other people inside it.

Dữ liệu từ điển: Từ điển Anh–Việt thichhoc.com (thichhoc-dict),
giấy phép CC BY-SA 4.0.
https://github.com/thichhoc-org/thichhoc-dict
Nguồn gốc: WordNet 3.1 (Princeton), CMUdict (CMU), Wiktionary.
Đã chỉnh sửa dữ liệu.

Glim indexes selected fields in SQLite. The modified dictionary and the
lists of acronyms and pronunciations retain [CC BY-SA 4.0](https://creativecommons.org/licenses/by-sa/4.0/).
See dict-LICENSE for the original notices and credits.txt for the full
credits, including WordNet and CMUdict. Settings shows the same text. Additional entries come from
[Wiktionary](https://en.wiktionary.org), [Wikipedia](https://en.wikipedia.org/wiki/Category:Redirects_from_abbreviations)
and [Wikidata](https://www.wikidata.org) (CC0).

* [English OCR](https://github.com/tesseract-ocr/tessdata_fast): Tesseract, Apache 2.0, see tessdata-LICENSE.
* [English tagger](https://github.com/nltk/nltk_data): Matthew Honnibal, MIT, see tagger-LICENSE.
* [Firefox Translations](https://github.com/mozilla/translations): Mozilla's English to Vietnamese model,
  unchanged in en-vi, [MPL 2.0](https://www.mozilla.org/MPL/2.0/).

Glim uses dynamically loaded [Qt](https://code.qt.io/cgit/qt/) and
[KDE Frameworks](https://invent.kde.org/frameworks) libraries. The runtime
libraries retain their own licenses. You may replace the LGPL libraries
with compatible versions and reverse engineer for debugging those changes.
THIRD-PARTY.json lists each bundled library with its version and where it
came from. To request corresponding source for these libraries,
[open an issue](https://github.com/clover1417/glim/issues)
and include the Glim release, operating system and CPU architecture.
