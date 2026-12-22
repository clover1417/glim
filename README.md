# Glim

Glim is an English to Vietnamese screen dictionary for Linux. Point at text and hold **Alt** in any application. Press **F6** while holding Alt to expand the entry. In Silver Palace, right-click also expands it. The card shows the contextual Vietnamese meaning, a translated phrase when it adds information, and **Gốc** when the standalone meaning differs. The English phrase comes last, with the word or compound underlined. Expand for the standalone translation, usage notes where available, dictionary detail and the full sentence. Release the shortcut to dismiss. The overlay stays out of the focus chain.

## Build and install

Requires a C++20 compiler, CMake 3.22+, Ninja, pkg-config, Qt 6.5+ (Widgets, Quick, Quick Controls 2, D-Bus, Concurrent, Network and Sql with the SQLite driver), KDE Frameworks 6 GlobalAccel and StatusNotifierItem, wayland-client and wayland-scanner, Tesseract 5, libxcb with XInput and xcb-util-keysyms. Python 3 with sqlite3 builds the dictionary index. The app itself runs natively. CMake verifies the downloaded assets against pinned SHA-256 digests. For offline builds place the matching eng.traineddata, english-pos.zip and thichhoc.tar.gz in the build directory before configuring.

Data: [Tesseract English fast LSTM](https://github.com/tesseract-ocr/tessdata_fast), [NLTK English averaged perceptron](https://github.com/nltk/nltk_data/blob/gh-pages/packages/taggers/averaged_perceptron_tagger_eng.xml) (Matthew Honnibal, MIT), [thichhoc-dict](https://github.com/thichhoc-org/thichhoc-dict) (WordNet 3.1, CMUdict, Wiktionary). The derived SQLite index selects fields and indexes inflections. It retains [CC BY-SA 4.0](https://creativecommons.org/licenses/by-sa/4.0/). See **Dictionary credits** in settings and the installed dict-LICENSE for attribution.

```sh
make install
~/.local/bin/glim on
```

The default prefix is ~/.local. Set PREFIX and JOBS for another prefix or parallelism. Start **Glim** from the application menu to adjust the card, preview it and enable or pause the reader. Closing preferences leaves the background reader active. Click the Glim tray icon for preferences, middle-click to toggle lookup, or right-click for the menu. Settings transitions can be disabled in Advanced. The lookup card has no animation delay.

## Commands

| Command | Action |
| --- | --- |
| `glim on`, `glim off` | Start or pause. Pausing releases inputs and stops sampling. |
| `glim gui` | Live preview, typeface, size, colors, placement, hotkeys and prefetch. |
| `glim tui` | Interactive terminal menu with per-app shortcuts, card appearance, advanced options and pause/resume. |
| `glim profiles` | Print the active configuration including per-app exceptions. |
| `glim set app:firefox hold=Ctrl+Shift+K expand=D mode=document` | Add or change an override for an exact application ID. |
| `glim set default hold=Alt expand=F6 screenshot=F8` | Edit the shared profile. Other sections are silver, widget and general. |
| `glim remove firefox` | Remove that override and return to the shared profile. |
| `glim status --json` | Current target, completed cache entries, request count and timings. |
| `glim config` | Print the XDG config path, normally ~/.config/glim/glim.conf. |
| `glim config init`, `glim config edit`, `glim config check` | Create if missing, open in VISUAL or EDITOR, validate. |
| `glim apps`, `glim allow CLASS` | List application IDs or create a separate enabled profile. An ID covers all windows of the app. |
| `glim reload` | Reload manually. Saving the file also reloads it. Invalid edits keep the last valid configuration. |
| `glim quit` | Close the reader and release the in-memory cache. |
| `glim serve` | Run the reader in the foreground for diagnostics. |

## Screenshot for a report

Hold **Alt** over a word and tap **F8**. You can press F8 before the card opens. Keep holding Alt while the lookup finishes, then paste with Ctrl+V. Glim copies the current monitor with the visible card, including expanded details. If the card is already visible, the copy is immediate. If lookup fails, Glim copies the screen after 1.2 seconds or when you release Alt so you can report the missing card. It does not automatically upload or save the screenshot. This shortcut can be reassigned in Shortcuts, in the terminal menu, or with `glim set silver screenshot=F9`.

On KDE Plasma with the Alt profile, **Meta+Shift+S** during lookup opens Spectacle's region selector. The selected area passes through a private temporary directory in the session runtime folder and is removed once Glim reads it into the clipboard. Print Screen also works when the desktop receives the chord. Some Linux keyboards reserve Alt+Print Screen for [SysRq](https://docs.kernel.org/admin-guide/sysrq.html). Prefer the dedicated copy key there.

## Applications and shortcuts

In **Shortcuts**, choose All applications, Silver Palace, or Add application. Pick a running app or enter its ID. Click a key field to record a shortcut, then Apply changes. To exclude an app, disable lookup for that profile. A per-app section overrides the default. To allow only chosen apps, disable the default and enable the individual profiles.

Use Alt, a pair of modifiers, or Ctrl, Alt, Shift or Meta with a letter, digit, Space or F1 through F12. The extra detail key must differ from the lookup trigger. An X11 application can still receive the lookup keys or a mouse button, especially in games with pointer grabs. Choose a different binding if the app uses it. Right-click detail is supported only on X11/XWayland.

* X11 and XWayland: direct XCB capture of the active window. Steam games start with game recognition. Silver Palace has its own subtitle and Interaction Log prefetch.
* Native Wayland on KDE Plasma: the installed [KWin scripts](https://develop.kde.org/docs/plasma/kwin/api/) identify the active window and report the pointer only during lookup. Glim uses [KGlobalAccel](https://api.kde.org/kglobalaccel.html), the KDE keystate protocol and [ScreenShot2](https://github.com/KDE/kwin/blob/v6.8.4/src/plugins/screenshot/screenshotdbusinterface2.cpp) for a local crop. The tray reader uses XWayland for non-activating card placement. If a desktop shortcut is occupied, Glim reports the conflict rather than replacing it. Set `wayland = false` in [general] to disable this integration. Other Wayland compositors and protected surfaces are outside this backend.
* Recognition defaults to `mode = auto`. Glim estimates contrast near the pointer, separates glyphs from nearby icons and rules, and scales small text before OCR. If the pointer misses, auto tries a second segmentation pass. Use `game` or `document` for the corresponding window policy without this retry.

[Default configuration](assets/glim.conf) uses UTF-8 section names and key = value lines. Comments start with # on their own line. Text colors must meet a contrast ratio of 4.5:1 against the background. Scale applies on top of the desktop scale. The widget uses logical pixels.

## Recognition and terminology

The tracker first compares foreground strokes in word boxes. When animation changes their brightness, it checks whether the same edges remain visible across the words, allowing a small shared shift. A cropped reading cannot replace a complete phrase while its letters remain visible. Glim rechecks for changed words and extra lines. If only a fragment is legible at first, the card can show a local dictionary entry while the reader looks for the complete line for up to 800 ms. A smaller distance readout on a separate line stays selectable without changing the instruction. Six recent hover regions and one subtitle block are retained per active window. Entry reuse requires a new visual check.

[Terminology](assets/terminology.conf) is a UTF-8 dictionary. Use `~/.config/glim/terminology.conf` for local overrides. A section is either `[game]` or `[document]`. Use exact capitalization, one term per line, in the format `source = English expansion | Vietnamese meaning`. A value of `-` disables a shipped term. Glim expands recognized terms for translation while keeping the original English text and underline on the card.

## Data and latency

* The reader checks the active window before subscribing to shortcuts. During game prefetch it samples the subtitle band and checks the Interaction Log heading. In the log it prepares the speaker block under a stationary pointer. Set prefetch = false under [silver] for hold-only behavior. Other profiles always use hold-only lookup.
* A single low-priority OCR worker reads the selected block and its word positions. The tracker checks for both changes in known text and continued text outside its previous bounds. OCR and English part-of-speech tagging run locally. Group boundaries follow grammar with no fixed window of words.
* Each new block sends its English text, uncached words and phrases as one request to the Google Translate web endpoint. No screenshots are uploaded. This endpoint is unofficial and may change or throttle. Only enable apps whose visible text you want to share. Expanding a word requests dictionary detail separately.
* While the online lookup runs, the card can show a provisional standalone meaning from memory or the local English-Vietnamese dictionary, labeled Gốc. The final matcher prefers phrases attested in the translated sentence. If it cannot isolate the word it can show the phrase or standalone sense. The entire sentence is reserved for expansion. OCR, tagging and word alignment are estimates. If the batch omits a standalone meaning, Glim also requests the dictionary entry for that word.
* Glim keeps 48 translated blocks, 128 online dictionary entries and 2,048 recent word or phrase hints in memory. Moving between prepared words needs no more requests. The first uncached contextual translation depends on the network. In `glim status --json`, first_meaning_ms includes provisional meanings and card_ready_ms waits for the completed page. Both measure software handling up to submission to Qt, excluding the input polling interval and monitor scanout.

## Tests

```sh
make test
build/glim-replay path/to/dialogue.png 960 810 --offline
build/glim-replay --text 'his DMG' 1 --offline
QT_QPA_PLATFORM=offscreen build/glim-motion-tests path/to/clip.mov
QT_QPA_PLATFORM=offscreen build/glim-motion-tests --frames path/to/frames 460 133 game 100 'Reconstruct the scene'
```

On KDE, run `bash tests/plasma.sh` after building to check that a saved Alt+F8 action copies a screenshot on startup and after an abrupt reader restart. It uses a private D-Bus session, virtual KWin display and clipboard. The test requires `kdialog`, XWayland and `busctl`.

For a screenshot, use physical image coordinates. Add `--sub` for subtitles or `--desktop` for document mode. For typed text, supply the zero-based word index. Omitting `--offline` sends the recognized text to Google Translate and measures cold and cached lookups. Add `--card path/to/new.png` to save the resulting card.

The motion test uses the Qt card and OCR pipeline with simulated input, capture and translation. With no argument it animates an icon, strokes behind the text and motion outside the text area. With a clip, FFmpeg samples 25 central background patches at 1.2 samples per second. The test renders new outlined labels on these backgrounds. It checks independent reads, a continuous hover, one changed letter, a replacement objective and disappearance. This separates background interference from the camera angle, screen reflections and compression of filmed letters. It measures neither game frame rate nor live network latency.

Use `--frames DIRECTORY X Y MODE INTERVAL_MS PHRASE` to replay recorded text without drawing new labels. Supply numbered PNG or JPG frames in filename order, aligned to a 1920 x 1080 canvas (top-left crops are supported). Choose `game` or `document`, a stationary pointer position and the expected English phrase. The offline test loops twice and checks for a first result within the first pass, no card hides or missing samples thereafter, and exactly one translation submission containing the expected phrase. Use a sequence with unchanged wording but varying backgrounds.

## Source map

- **reader**, **textlines**, **texttrack**: pixel segmentation, line grouping, OCR, bounding boxes.
- **phrases**, **dialogue**: English tagging, grouping, source spans and bilingual alignment.
- **lexicon**, **translation**, **terminology**: local dictionary, web requests, request coalescing and cache.
- **screen**, **plasma**, **engine**: window selection, input, capture and asynchronous lifecycle.
- **tray**, **card**, **preferences**, **ui/Main.qml**, **config**: tray controls, Qt rendering, preview and validated hot reload.
- **main**, **commands**: CLI, terminal menu and per-user local socket. No administrator access or game injection.
