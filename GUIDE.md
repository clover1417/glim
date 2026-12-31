# Glim development and desktop guide

Glim is an English to Vietnamese screen dictionary for linux and windows, with an experimental macOS 14+ backend. Point at a word in any application and hold **Alt**. A card shows what the word means in that sentence. Release Alt to close it.

The card lists, from top to bottom:

1. the Vietnamese meaning in this sentence,
2. the translated phrase, when it adds something,
3. **Gốc**, the standalone meaning, when it differs,
4. the English phrase with your word underlined.

For an acronym or a unit, the third line is what the letters stand for. The words around it and the translated sentence decide between several senses, so `TLS` is Transport Layer Security in a text about certificates and tumor lysis syndrome in one about chemotherapy. A name that is the same in both languages, such as megabyte, comes with a short explanation. F6 lists what else the letters can mean.

Alt+F6 shows the part of speech in parentheses, such as `river (n)` or `they (pron)`, followed by the pronunciation and English definition when available. If the dictionary omits the part of speech, glim uses the sentence tagger. Glim ranks senses using the selected occurrence, its grammatical role, the translation and nearby words. It can show two close matches or omit the English explanation when the dictionary has no supported match. Words such as `lead`, whose sound depends on the meaning, come without a pronunciation.

| Keys | Action |
| --- | --- |
| Hold Alt | Look up the word under the pointer |
| F6 while holding | Show the full sentence, dictionary details and usage notes |
| F8 while holding | Copy the screen with the card to the clipboard |
| Meta+Shift+S while holding | Select a region to copy (kde plasma only) |

All keys can be changed for every application or for a single one.

## Install

### Linux with current libraries

This covers arch, fedora, opensuse tumbleweed, debian 13, ubuntu 26.04 and distributions made from them. `packages.sh` installs what the build needs. On arch it also updates the system, because arch does not support partial updates.

```sh
sudo sh tests/desktops/packages.sh libraries
make install
glim on
```

On another distribution, install a C++20 compiler, cmake 3.22, ninja, pkg-config, python 3, qt 6.5 (Widgets, Quick, Quick Controls 2, Quick Dialogs, D-Bus, Concurrent, Network, Sql with sqlite), kde frameworks 6 (GlobalAccel, GuiAddons, StatusNotifierItem, kirigami), LayerShellQt, tesseract 5, wayland-client, wayland-scanner, libxcb with XInput and XTEST, and xcb-util-keysyms. The settings window looks best with `qqc2-desktop-style`.

This installs to `~/.local`. Set `PREFIX` for another place and `JOBS` for more parallel compilers. CMake downloads the language data once and checks it against fixed SHA-256 digests. For an offline build, put `eng.traineddata`, `english-pos.zip`, `thichhoc.tar.gz` and the unpacked `en-vi/` directory in the build directory first.

### Portable linux packages

Run `make portable` with podman or docker on the target architecture. It builds in a clean container and writes an archive and a debian package to `build/dist/`. The distributed terminal command is `glim-dict`. Both packages install under `/opt/glim` and include the matching loader, libraries and qt plugins. Use the debian package on debian, ubuntu and mint, or extract the archive at `/` on other distributions. Select the package for the CPU: x86-64 and ARM64 have separate binaries.

An ordinary `make install` uses the host toolchain and system libraries. Some distributions build even the C startup files and loader for newer CPUs. For distribution, the x86-64 container targets baseline x86-64. The packager rejects higher ISA requirements in the program, libraries and plugins. A higher level in `ISA used` can describe optional accelerated routines selected at runtime. CI also runs the packaged executable and an offline translation under QEMU with x86-64-v2 features disabled.

### Windows 10 and 11

Use the same MSYS2 toolchain shell for building and packaging. `tools/windows.sh` collects glim in one folder. Copy the folder anywhere and start `bin/glimw.exe`.

The **Desktops** workflow attaches the requested builds as `Glim-Linux`, `Glim-Linux-arm64`, `Glim-Windows`, `Glim-Windows-arm64` and `Glim-macOS-*`. For windows, `delivery-windows` and `delivery-windows-arm` hold the ZIP and a setup program made with inno setup from `tools/windows.iss`. It installs for one person and needs no administrator.

### macOS 14 or later (experimental)

The apple backend uses ScreenCaptureKit for a single window, Carbon for shortcut registration, and the accessibility API for exact text when permitted. Use Option for Alt, Control for Ctrl and Command for Meta. Screen Recording permission is needed for lookup. Accessibility permission is optional. Profiles use bundle identifiers when available.

Build with xcode 15.3 or newer and C++20, qt 6, kirigami 6, tesseract, python 3, pkg-config and cmake. The [desktop workflow](.github/workflows/desktops.yml) uses conda-forge binaries for both mac architectures and builds kirigami separately. It sets the QML import path for development. The mac jobs package the app, extract it, start the reader offline and check the Cocoa settings window. A separate ScreenCaptureKit test reads a live fixture window, verifies two color samples and recognizes the text. Without Screen Recording permission that test fails.

## Settings

The commands below use the source install name `glim`. For a packaged linux or scoop install, substitute `glim-dict`.

Open **Glim** from the application menu or run `glim` in a terminal. Run `glim config` for the location of the shared file (`~/.config/glim/glim.conf` on linux). `glim config init` fills the [template](assets/glim.conf) with the same defaults used by the parser and both editors. Saving applies the changes. If the file disappears or cannot be parsed, the running reader keeps the last valid settings and reports a warning.

In the window, use **Ctrl+Tab** and **Ctrl+Shift+Tab** to switch pages:

* **Lookup** sets the shortcuts, hold delay, text recognition mode and online translation preference.
* **Appearance** previews the font, size, colors and placement with the same renderer as the popup. Select **Show details** to check longer entries. Use **Esc** to return.
* **Applications** lets you search for a profile, pick an open application or enter its ID. Application IDs are case-insensitive. New profiles follow the shared shortcuts until you override them. Select a profile to edit its settings or use its switch to pause lookups there. Enabling a password manager requires confirmation in the window.

The live terminal view also opens with `glim tui`. **Space** starts or pauses the reader. **Q** closes the view without changing the reader’s current state.

* **Recent**: use the arrow keys to select a word, **Enter** for its full entry and **/** to search in English or Vietnamese.
* **Tab** and **Shift+Tab** switch pages. In **Profiles**, press **A** to pick an open application or type its ID. **D** removes an override after confirmation.
* Press **Enter** to edit a field or use **Left** and **Right** to change a value. **S** saves the page. **Esc** goes back. **E** opens `glim.conf` in your editor. **?** lists the keys.

Set `GLIM_NO_MOTION=1` for a still header or `GLIM_NO_IMAGES=1` for terminal cells instead of images.

The live preview stays visible on all three pages. Use its arrows to browse recent lookups. Select **Show details** or click the card for a larger view. The left and right arrow keys move between entries and **Esc** returns to your settings. The list is shared with the terminal view and stays in memory until the reader quits.

| Command | Action |
| --- | --- |
| `glim on`, `glim off` | Start or pause the reader |
| `glim gui`, `glim tui` | Settings in a window or in the terminal |
| `glim apps` | List the IDs of open applications |
| `glim set app:firefox hold=Ctrl+Shift+K mode=document` | Use other keys in one application |
| `glim set app:Player mode=game prefetch=true` | Read subtitles in advance for the app with ID `Player` |
| `glim set app:firefox enabled=false` | Never read an application |
| `glim remove firefox` | Go back to the shared settings |
| `glim recent` | Words looked up since the reader started |
| `glim status --json` | Current application, counters and timings |
| `glim config edit`, `glim config check` | Edit or validate the file |
| `glim set general online=false` | Translate locally and keep the setting after restart |
| `glim serve --replace` | Run the updated reader in the foreground, keeping Recent and the reader's on or paused state |
| `glim quit` | Close the reader and clear Recent |

The keys must stay down for `delay_ms` (150) before the card opens. A shorter press, such as Alt+Tab, shows nothing and sends nothing. Common password managers are excluded by default, including on upgrades. Glim respects explicit overrides. Removing an override for one of these applications restores the exclusion.

## How it reads text

Automatic mode tries these sources in order. It does not use window titles or lists of games.

1. **The application itself**, through the accessibility bus. The text is exact and arrives in a few milliseconds. The position is checked against the screen before it is trusted.
2. **Document recognition** for ordinary windows, with the layout analysis of tesseract. Words that look misspelled are read again at another size.
3. **Game recognition**, which separates letters from moving backgrounds.

On linux with AT-SPI, glim announces itself to the desktop as an assistive program, the way a screen reader does, and asks each window for its text on your first lookup there. Chrome, chromium and electron applications then share their pages without any start-up flag.

* That first lookup in an application still reads the pixels. The next ones use the exact text.
* The desktop remembers the announcement. If it was off, applications that were already open notice it when they next start, and glim shows a message once.
* A browser does some extra work for each page while it shares text. It starts with your first lookup in that browser.
* When an application reports positions that do not match the screen, glim recognises the pixels instead. KWrite and konsole are such cases.

Choose **Document** to limit recognition to accessible text and document OCR. **Game** uses picture recognition directly and enables game terminology. The same modes are available for every application.

**Read in advance** is off by default. Enable it on an individual profile only. In Game mode, glim looks for subtitle lines in the lower third of the focused window. Other modes read around a stationary pointer where the desktop supplies its location without taking input. `interval_ms` controls how often glim checks for changes. Glim suspends advance reading if the desktop reports an ambiguous group of applications.

A legacy `[silver]` section remains unassigned. Under **Applications**, select **Use my old profile for the next app I add** and choose the intended application. This transfers its settings without turning on advance reading. Existing `[app:ID]` sections keep their application IDs.

## Speed

Glim can start recognition during the hold delay. Mozilla's English to Vietnamese model produces the local translation. Dictionary entries and context can refine an ambiguous word. With online translation enabled, a later reply can replace the first translation. Draft meanings use a softer accent only if it preserves text contrast.

Without a network, or when the service does not answer, the translation from your computer stays.

`glim status --json` reports the last lookup, counted from the key press: `card_open_ms`, `first_meaning_ms` and `card_ready_ms`. `source` tells whether the text came from the `application` or the `screen`.

## Supported desktops

* **KDE Plasma 6 on Wayland**: native and xwayland windows. Glim reads the window under the pointer, whichever window has the focus. KWin reports the modifier keys, the focused window and, during a lookup, the pointer with the window below it. Glim sleeps in between. With plasma 5, choose the X11 session at login.
* **Hyprland 0.56 or newer** with a lua configuration: native and xwayland windows under the pointer, without a change to your configuration. Glim adds its shortcuts to the running session and removes them when it closes.
* **GNOME 46 or newer on Wayland**: native and xwayland windows under the pointer. GNOME only answers its own extensions. Glim adds one the first time it starts, log out and in once after that. On older releases, choose the xorg session at login.
* **Sway 1.7 or newer**: native and xwayland windows under the pointer. When sway draws the pointer itself, as with `WLR_NO_HARDWARE_CURSORS=1`, the pointer is part of the picture and can hide a letter.
* **niri 25.08 or newer**: native windows, and X11 windows through xwayland-satellite. niri does not tell where tiled windows are, so glim reads the screen around the pointer.
* **COSMIC 1.0 or newer**: native and xwayland windows under the pointer, after one change. COSMIC keeps the modifier keys to itself at first. Open Settings, Applications, X11 applications compatibility, and set Global shortcuts in X11 applications to Modifiers. Glim reminds you while this is missing. The pointer can be part of the first picture and hide a letter until the next look, a quarter of a second later.
* **labwc 0.8.2 or newer**, also below lxqt, xfce, budgie and raspberry pi os: native and xwayland windows. labwc does not tell where windows are, so glim reads the screen around the pointer. While an input method such as fcitx is active in a text field, labwc does not report the modifier keys.
* **X11**: xfce, cinnamon, mate, lxqt, plasma, i3, awesome, bspwm, icewm, fluxbox, herbstluftwm and other window managers. Glim reads the window under the pointer. Right-click can also open the details here and in xwayland windows that have the focus.
* **Windows 10 and 11**: the window under the pointer. Windows keeps programs that run as administrator and exclusive full-screen games closed to glim. Borderless full screen works.

On other wayland desktops, such as wayfire and river, no interface reports the modifier keys. Glim reads X11 windows only there. Set `wayland = false` under `[general]` to do the same everywhere.

KDE shows a larger pointer for two seconds after quick back and forth movement. It is part of the picture and can hide a letter for that time.

## Privacy

Glim processes screenshots and the first translation on your computer. For local translation only, open **Lookup** and turn off **Use Google Translate**, or set `online = false` under `[general]`. This setting also applies to advance reading.

By default glim sends the English passage and uncached words, phrases and expanded terms to google translate. When you opt into advance reading, this can include subtitles or text near the pointer before you hold the shortcut. The web endpoint is unofficial and can change or slow down. After a failure glim waits 2 seconds, then longer, up to a minute.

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
python3 tests/idioms.py build/glim-replay
python3 tests/desktops/run.py build kde sway xfce
bash tests/plasma.sh
build/glim-page-tests tests/pages/1 --verbose
build/glim-replay screenshot.png 960 810 --desktop --offline
build/glim-replay --text 'his DMG' 1 --offline
build/glim-motion-tests --synthetic
build/glim-motion-tests clip.mov
```

`tests/desktops/run.py` starts private desktops, each with its own screen, keyboard and pointer, and looks words up there. Every desktop you name has to start, and a missing one fails the run. The **Desktops** workflow does the same on arch, debian, fedora, ubuntu, opensuse, mint and windows. The ARM64 job installs its debian package on a native linux ARM64 runner and exercises X11. Hyprland needs a graphics card, so it is tested on a real computer. `tests/plasma.sh` checks that kde keeps the saved screenshot shortcut. The page tests check every labeled position by default. Use `--sample` for a shorter run. If ffmpeg is available, CTest also checks independent title and action recognition on 25 synthetic moving backgrounds. `tests/idioms.py` scores 53 sentences where a word is easy to misread and fails when one that used to be right goes wrong. `glim-offline-tests` separately checks Vietnamese headlines and English definitions against fixed sentences. These regression examples do not measure accuracy on arbitrary text. `glim-replay` reads one word of a screenshot, given its pixel coordinates. Use `--sub` for subtitles. `--text` takes a zero-based word index. `--offline` prints the local translation, selected meaning and request count. Without `--offline` it also sends the text to the translation service.

`python3 tools/demo.py build` records `docs/discord.gif` again on a hidden screen, using a picture of a real discord window. Add `bank` at the end to record `docs/bank.gif`. It needs pyside6, the Noto fonts, xvfb, openbox, xdotool and ffmpeg. Run it whenever the card changes.

| Source | Role |
| --- | --- |
| `engine` | Lookup life cycle, caches and timing |
| `inspection` | Worker-side capture, change detection, recognition and local model warmup |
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
* [thichhoc-dict](https://github.com/thichhoc-org/thichhoc-dict), from WordNet 3.1, CMUdict and wiktionary. The derived index keeps [CC BY-SA 4.0](https://creativecommons.org/licenses/by-sa/4.0/).
* [Firefox Translations](https://github.com/mozilla/translations) English to Vietnamese model, [MPL 2.0](https://www.mozilla.org/MPL/2.0/). It is used unchanged.
* [Acronyms](assets/acronyms.tsv.gz) from [wiktionary](https://en.wiktionary.org), [CC BY-SA 4.0](https://creativecommons.org/licenses/by-sa/4.0/), and the lists of abbreviations on [wikipedia](https://en.wikipedia.org/wiki/Category:Redirects_from_abbreviations), with names and explanations from [wikidata](https://www.wikidata.org), CC0. `tools/acronyms.py` collects them.
* [Words with several pronunciations](assets/heteronyms.txt) from [wiktionary](https://en.wiktionary.org/wiki/Category:English_heteronyms), [CC BY-SA 4.0](https://creativecommons.org/licenses/by-sa/4.0/). `tools/heteronyms.py` collects them.
