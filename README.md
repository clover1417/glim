# Glim

Glim is an English to Vietnamese screen dictionary for Linux and Windows. Point at a word in any application and hold **Alt**. A card shows what the word means in that sentence. Release Alt to close it.

The card lists, from top to bottom:

1. the Vietnamese meaning in this sentence,
2. the translated phrase, when it adds something,
3. **Gốc**, the standalone meaning, when it differs,
4. the English phrase with your word underlined.

For an acronym or a unit, the third line is what the letters stand for. The words around it and the translated sentence decide between several senses, so `TLS` is Transport Layer Security in a text about certificates and tumor lysis syndrome in one about chemotherapy. A name that is the same in both languages, such as megabyte, comes with a short explanation. F6 lists what else the letters can mean.

F6 also gives the pronunciation and an English explanation from the dictionary on your computer. A word with several meanings gets the one that fits the sentence, so `bank` is a financial institution in a text about money and sloping land in one about a river. When two meanings fit about equally, the card shows both. Words such as `lead`, whose sound depends on the meaning, come without a pronunciation.

| Keys | Action |
| --- | --- |
| Hold Alt | Look up the word under the pointer |
| F6 while holding | Show the full sentence, dictionary details and usage notes |
| F8 while holding | Copy the screen with the card to the clipboard |
| Meta+Shift+S while holding | Select a region to copy (KDE Plasma only) |

All keys can be changed for every application or for a single one.

## Install

### Linux with current libraries

This covers Arch, Fedora, openSUSE Tumbleweed, Debian 13, Ubuntu 26.04 and distributions made from them. `packages.sh` installs what the build needs. On Arch it also updates the system, because Arch does not support partial updates.

```sh
sudo sh tests/desktops/packages.sh libraries
make install
glim on
```

On another distribution, install a C++20 compiler with OpenMP, CMake 3.22, Ninja, pkg-config, Python 3, Qt 6.5 (Widgets, Quick, Quick Controls 2, D-Bus, Concurrent, Network, Sql with SQLite), KDE Frameworks 6 (GlobalAccel, GuiAddons, StatusNotifierItem, Kirigami), Kirigami Addons, LayerShellQt, Tesseract 5, wayland-client, wayland-scanner, libxcb with XInput and XTEST, and xcb-util-keysyms. The settings window looks best with `qqc2-desktop-style`.

This installs to `~/.local`. Set `PREFIX` for another place and `JOBS` for more parallel compilers. CMake downloads the language data once and checks it against fixed SHA-256 digests. For an offline build, put `eng.traineddata`, `english-pos.zip`, `thichhoc.tar.gz` and the unpacked `en-vi/` directory in the build directory first.

### Linux with older libraries

Linux Mint 22, Ubuntu 24.04, Debian 12 and openSUSE Leap 16 lack KDE Frameworks 6. For them, `tools/linux.sh` packs Glim with every library it needs, as a `.deb` and as an archive to unpack over `/`. Both put it in `/opt/glim`.

### Windows 10 and 11

`tools/windows.sh` collects Glim in one folder. Copy the folder anywhere and start `bin/glimw.exe`.

The **Desktops** workflow builds and tests both packages. They are attached to its run as `Glim-Linux` and `Glim-Windows`.

## Settings

Open **Glim** from the application menu or run `glim` in a terminal. Both edit `~/.config/glim/glim.conf`, and changes apply when the file is saved. The [default file](assets/glim.conf) explains each value.

The live terminal view also opens with `glim tui`. **Space** starts or pauses the reader. **Q** closes the view without changing the reader’s current state.

* **Recent**: use the arrow keys to select a word, **Enter** for its full entry and **/** to search in English or Vietnamese.
* **Tab** and **Shift+Tab** switch pages. In **Profiles**, press **A** to pick an open application or type its ID. **D** removes an override after confirmation.
* Press **Enter** to edit a field or use **Left** and **Right** to change a value. **S** saves the page. **Esc** goes back. **E** opens `glim.conf` in your editor. **?** lists the keys.

Set `GLIM_NO_MOTION=1` for a still header or `GLIM_NO_IMAGES=1` for terminal cells instead of images.

The window and the terminal both preview cards using words you looked up recently. They stay in the memory of the running reader and are never written to disk.

| Command | Action |
| --- | --- |
| `glim on`, `glim off` | Start or pause the reader |
| `glim gui`, `glim tui` | Settings in a window or in the terminal |
| `glim apps` | List the IDs of open applications |
| `glim set app:firefox hold=Ctrl+Shift+K mode=document` | Use other keys in one application |
| `glim set app:firefox enabled=false` | Never read an application |
| `glim remove firefox` | Go back to the shared settings |
| `glim recent` | Words looked up since the reader started |
| `glim status --json` | Current application, counters and timings |
| `glim config edit`, `glim config check` | Edit or validate the file |
| `glim quit` | Close the reader |

The keys must stay down for `delay_ms` (150) before the card opens. A shorter press, such as Alt+Tab, shows nothing and sends nothing. Common password managers are excluded from the start.

## How it reads text

Glim uses the first source that works:

1. **The application itself**, through the accessibility bus. The text is exact and arrives in a few milliseconds. The position is checked against the screen before it is trusted.
2. **Document recognition** for ordinary windows, with the layout analysis of Tesseract. Words that look misspelled are read again at another size.
3. **Game recognition**, which separates letters from moving backgrounds.

There is nothing to set up for this. Glim announces itself to the desktop as an assistive program, the way a screen reader does, and asks each window for its text on your first lookup there. Chrome, Chromium and Electron applications then share their pages without any start-up flag.

* That first lookup in an application still reads the pixels. The next ones use the exact text.
* The desktop remembers the announcement. If it was off, applications that were already open notice it when they next start, and Glim shows a message once.
* A browser does some extra work for each page while it shares text. It starts with your first lookup in that browser.
* When an application reports positions that do not match the screen, Glim recognises the pixels instead. KWrite and Konsole are such cases.

In Silver Palace, Glim prepares subtitles and the hovered Interaction Log entry in advance. Set `prefetch = false` under `[silver]` to read only while the keys are held.

## Speed

Glim reads and translates the text while the hold delay runs, so the card opens right after it with the meaning in this sentence. That first translation comes from Mozilla's model on your computer and takes a few milliseconds. The headline is slightly paler until the translation service, which is more accurate, has answered. Every other word of that text is then ready at once.

Without a network, or when the service does not answer, the translation from your computer stays.

`glim status --json` reports the last lookup, counted from the key press: `card_open_ms`, `first_meaning_ms` and `card_ready_ms`. `source` tells whether the text came from the `application` or the `screen`.

## Supported desktops

* **KDE Plasma 6 on Wayland**: native and XWayland windows. Glim reads the window under the pointer, whichever window has the focus. KWin reports the modifier keys, the focused window and, during a lookup, the pointer with the window below it. Glim sleeps in between. With Plasma 5, choose the X11 session at login.
* **Hyprland 0.56 or newer** with a Lua configuration: native and XWayland windows under the pointer, without a change to your configuration. Glim adds its shortcuts to the running session and removes them when it closes.
* **GNOME 46 or newer on Wayland**: native and XWayland windows under the pointer. GNOME only answers its own extensions, so Glim adds one the first time it starts. Log out and in once after that. On older releases, choose the Xorg session at login.
* **Sway 1.7 or newer**: native and XWayland windows under the pointer. When Sway draws the pointer itself, as with `WLR_NO_HARDWARE_CURSORS=1`, the pointer is part of the picture and can hide a letter.
* **niri 25.08 or newer**: native windows, and X11 windows through xwayland-satellite. niri does not tell where tiled windows are, so Glim reads the screen around the pointer.
* **COSMIC 1.0 or newer**: native and XWayland windows under the pointer, after one change. COSMIC keeps the modifier keys to itself at first. Open Settings, Applications, X11 applications compatibility, and set Global shortcuts in X11 applications to Modifiers. Glim reminds you while this is missing. The pointer can be part of the first picture and hide a letter until the next look, a quarter of a second later.
* **labwc 0.8.2 or newer**, also below LXQt, Xfce, Budgie and Raspberry Pi OS: native and XWayland windows. labwc does not tell where windows are, so Glim reads the screen around the pointer. While an input method such as Fcitx is active in a text field, labwc does not report the modifier keys.
* **X11**: Xfce, Cinnamon, MATE, LXQt, Plasma, i3, awesome, bspwm, IceWM, Fluxbox, herbstluftwm and other window managers. Glim reads the window under the pointer. Right-click can also open the details here and in XWayland windows that have the focus.
* **Windows 10 and 11**: the window under the pointer. Windows keeps programs that run as administrator and exclusive full-screen games closed to Glim. Borderless full screen works.

On other Wayland desktops, such as Wayfire and river, no interface reports the modifier keys. Glim reads X11 windows only there. Set `wayland = false` under `[general]` to do the same everywhere.

KDE shows a larger pointer for two seconds after quick back and forth movement. It is part of the picture and can hide a letter for that time.

## Privacy

Recognition, the dictionaries and the first translation run on your computer, and no image leaves it. The English text of the block under the pointer goes to the web endpoint of Google Translate, and so does a word that the dictionary lacks. That endpoint is unofficial and can change or slow down. After a failure Glim waits 2 seconds, then longer, up to a minute.

The service marks where each English word went in the Vietnamese sentence. These marks sometimes slip to a neighbour, so the dictionary and the model on your computer check them.

## Terminology

Put your own terms in `~/.config/glim/terminology.conf`, in the format of the [shipped file](assets/terminology.conf):

```
[game]
DMG = damage | sát thương
```

Capital letters matter. The value `-` turns a shipped term off.

## Development

```sh
make test
python3 tests/desktops/run.py build kde sway xfce
bash tests/plasma.sh
build/glim-page-tests tests/pages/1 --all --verbose
build/glim-replay screenshot.png 960 810 --desktop --offline
build/glim-replay --text 'his DMG' 1 --offline
build/glim-motion-tests clip.mov
```

`tests/desktops/run.py` starts private desktops, each with its own screen, keyboard and pointer, and looks words up there. Desktops that are not installed are skipped. The **Desktops** workflow does the same on Arch, Debian, Fedora, Ubuntu, openSUSE, Mint and Windows. Hyprland needs a graphics card, so it is tested on a real computer. `tests/plasma.sh` checks that KDE keeps the saved screenshot shortcut. The page tests compare recognition with the word positions reported by a browser. `glim-replay` reads one word of a screenshot, given its pixel coordinates. Use `--sub` for subtitles. Without `--offline` it also sends the text to the translation service.

| Source | Role |
| --- | --- |
| `engine` | Lookup life cycle, caches and timing |
| `screen`, `desktop/` | Windows, keys, pointer and capture. One file for each desktop |
| `accessible`, `document`, `reader`, `recognizers`, `textlines` | Sources of text |
| `texttrack` | Notices when text on screen changes |
| `phrases`, `lexicon`, `explanation`, `acronyms`, `terminology` | English grammar and dictionaries |
| `translation`, `meaning` | Requests and matching of words |
| `offline`, `network`, `pieces` | Translation on this computer |
| `card`, `tray`, `preferences`, `ui/` | Card, tray icon and settings window |
| `commands`, `tui.cpp`, `tui/` | Command line and live terminal view |

## Data

* [Tesseract English model](https://github.com/tesseract-ocr/tessdata_fast), Apache 2.0
* [NLTK perceptron tagger](https://github.com/nltk/nltk_data), MIT, by Matthew Honnibal
* [thichhoc-dict](https://github.com/thichhoc-org/thichhoc-dict), from WordNet 3.1, CMUdict and Wiktionary. The derived index keeps [CC BY-SA 4.0](https://creativecommons.org/licenses/by-sa/4.0/).
* [Firefox Translations](https://github.com/mozilla/translations) English to Vietnamese model, [MPL 2.0](https://www.mozilla.org/MPL/2.0/). It is used unchanged.
* [Acronyms](assets/acronyms.tsv.gz) from [Wiktionary](https://en.wiktionary.org), [CC BY-SA 4.0](https://creativecommons.org/licenses/by-sa/4.0/), and the lists of abbreviations on [Wikipedia](https://en.wikipedia.org/wiki/Category:Redirects_from_abbreviations), with names and explanations from [Wikidata](https://www.wikidata.org), CC0. `tools/acronyms.py` collects them.
* [Words with several pronunciations](assets/heteronyms.txt) from [Wiktionary](https://en.wiktionary.org/wiki/Category:English_heteronyms), [CC BY-SA 4.0](https://creativecommons.org/licenses/by-sa/4.0/). `tools/heteronyms.py` collects them.
