# Glim

You’re halfway through an argument and the writer calls it *watertight*. Your dictionary says *kín nước*. Great for a raincoat. A little less helpful here.

Glim looks up English words in Vietnamese, using the sentence you’re reading. Point at *watertight* and hold **Alt**. You’ll see **chặt chẽ** beside the word. Let go and keep reading.

Here it is on *bank*, once with money and once with a river:

![Glim shows ngân hàng for the bank where she deposited cash, then bờ for the bank of the river, with the definition and the whole sentence in Vietnamese](docs/demo.gif)

[Download Glim](https://github.com/clover1417/glim-dictionary/releases/latest) · [Install with updates](INSTALL.md) · [Report a problem](https://github.com/clover1417/glim/issues)

## Get Glim

| System | Download | Updates |
| --- | --- | --- |
| Windows | [x64](https://github.com/clover1417/glim-dictionary/releases/latest/download/Glim-Windows-x64.zip) · [ARM64](https://github.com/clover1417/glim-dictionary/releases/latest/download/Glim-Windows-arm64.zip) | [Scoop](INSTALL.md#windows) |
| macOS 14+, Apple silicon | [Apple silicon](https://github.com/clover1417/glim-dictionary/releases/latest/download/Glim-macOS-arm64.zip) | [Homebrew](INSTALL.md#macos) |
| Debian, Ubuntu, Mint | [amd64](https://github.com/clover1417/glim-dictionary/releases/latest/download/glim-dictionary_amd64.deb) · [arm64](https://github.com/clover1417/glim-dictionary/releases/latest/download/glim-dictionary_arm64.deb) | [APT](INSTALL.md#debian-ubuntu-and-linux-mint) |
| Arch, CachyOS | [Signed repository](INSTALL.md#arch-and-cachyos) | pacman |
| Fedora, openSUSE | [Signed repository](https://github.com/clover1417/glim-dictionary/blob/main/rpm/glim.repo) | [DNF](INSTALL.md#fedora) · [Zypper](INSTALL.md#opensuse) |

These are version 0.3.0, from the page where the downloads used to live. The next version comes out in this repository.

On Windows, extract the ZIP and open `Glim\bin\glimw.exe`. On a Mac, move **Glim.app** to Applications. The Mac builds are experimental and have no Apple notarization. See [first launch and screen permissions](INSTALL.md#macos).

On Linux, open **Glim** from the application menu or run `glim-dictionary gui`. [Desktop notes](INSTALL.md#desktop-notes) cover Wayland, XWayland and X11.

## Try it

Open Glim and switch on **Enable lookup**. You can point at text you can’t select, like a line of dialogue in a game or a scanned page in a PDF. On a Mac, hold **Option** instead of Alt.

Most of the time the first line is enough. When you want to know why Glim picked that meaning, keep holding the key and press **F6**. You’ll get the sentence, the part of speech, and a definition and pronunciation when available. **F8** copies the whole screen with the card on it.

If Alt already does something in your game, change the shortcut just for that game under **Applications**. You can also pause Glim in individual apps.

## What leaves your computer?

Screenshots stay on your computer. Glim reads the text and translates it locally first. **Use Google Translate** is on by default. It sends English text to Google for a second translation. Turn it off under **Lookup** to work entirely offline.

**Read in advance** is off by default. If you turn it on for an app, Glim can read subtitles or text near the pointer before you press a key. The same Google Translate setting applies.

## When a word comes out wrong

One word on its own can be hard to diagnose. If you [report a lookup](https://github.com/clover1417/glim/issues), include the sentence, the word you pointed at, and what you expected in Vietnamese. A short example you’re comfortable sharing is enough.

It does come out wrong. The repository keeps [53 sentences that are easy to misread](tests/idioms.tsv), and working offline Glim gives the expected word in 40 of them. The rest are waiting for a better idea.

## Working on Glim

[How to help](CONTRIBUTING.md) · [Build, settings and desktop integration](GUIDE.md) · [What changed](CHANGELOG.md) · [Publishing an update](RELEASING.md) · [Windows desktop tests](tests/desktops/WINDOWS.md)

## License

[GPL 3 or later](LICENSE). Use it, take it apart, change it. If you pass your version on, pass on its source too.

The dictionary, the models and the libraries come from other people and keep [their own licenses](NOTICE.md).
