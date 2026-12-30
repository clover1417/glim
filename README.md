<p align="center">
  <img src="assets/glim.svg" width="160" height="160" alt="">
</p>

<h1 align="center">glim</h1>

<div align="center">

English words in Vietnamese, without the raincoat.

[Download glim](https://github.com/clover1417/glim/releases/latest) · [Install with updates](INSTALL.md) · [Report a problem](https://github.com/clover1417/glim/issues)

![Glim shows ngân hàng for the bank where she deposited cash, then bờ for the bank of the river, with the definition and the whole sentence in Vietnamese](docs/demo.gif)

</div>

You're halfway through an argument somebody wrote on the internet, a good one. The points are stacking up. You're nodding along. Then comes the sentence that's supposed to settle it, the case is *watertight*. Never seen that word? Fair enough, that's what dictionaries are for. Yours says *kín nước*, which means that water can't get in.

So now there's a raincoat in the courtroom.

The annoying part is that the dictionary isn't wrong. *Kín nước* is exactly what you want to hear about a raincoat. It only got the one word, though. The meaning was in the rest of the sentence.

Glim looks up English words in Vietnamese, but it reads the sentence first. Point at *watertight*, hold **Alt**, and beside the word you'll see **chặt chẽ**. That's what you'd say about an argument with no holes in it. Let go of the key to keep reading, you're still on the same line.

The recording at the top does it with *bank* (once with money, once with a river).

## Get glim

There's no release in this repository yet, so these links go nowhere for now. You can [build it yourself](CONTRIBUTING.md#get-it-running) in the meantime.

| System | Download | Updates |
| --- | --- | --- |
| windows | [x64](https://github.com/clover1417/glim/releases/latest/download/Glim-Windows-x64.zip) · [ARM64](https://github.com/clover1417/glim/releases/latest/download/Glim-Windows-arm64.zip) | [scoop](INSTALL.md#windows) |
| macOS 14+ | [Apple silicon](https://github.com/clover1417/glim/releases/latest/download/Glim-macOS-arm64.zip) · [intel](https://github.com/clover1417/glim/releases/latest/download/Glim-macOS-x86_64.zip) | [homebrew](INSTALL.md#macos) |
| debian, ubuntu, mint | [amd64](https://github.com/clover1417/glim/releases/latest/download/glim-dictionary_amd64.deb) · [arm64](https://github.com/clover1417/glim/releases/latest/download/glim-dictionary_arm64.deb) | [APT](INSTALL.md#linux) |
| arch, cachyos | [Signed repository](INSTALL.md#linux) | [pacman](INSTALL.md#linux) |
| fedora, opensuse | [Signed repository](INSTALL.md#linux) | [DNF or zypper](INSTALL.md#linux) |

On windows, extract the ZIP and open `Glim\bin\glimw.exe`. On a mac, move **Glim.app** to Applications. The mac builds are experimental. Apple hasn't notarized them, so the [first launch](INSTALL.md#macos) takes a few extra steps.

On linux, open **Glim** from the application menu or run `glim-dictionary gui`. Every linux desktop has its own way of reading the screen, so check the [desktop notes](INSTALL.md#desktop-notes) for wayland, xwayland and X11.

## Try it

Open glim, switch on **Enable lookup**, point at a word anywhere on the screen and hold **Alt** (**Option** on a mac).

The text doesn't have to be selectable, because glim reads what's on the screen. Games work, even those old PDFs that are really just photos of paper.

Most of the time the first line is all you need. When the answer surprises you, keep holding the key and press **F6** to see how it got there. **F8** copies the whole screen with the card on it, if you want to show somebody.

Does Alt already do something in your game, like throwing a grenade? Change the shortcut for that game under **Applications**, or pause glim there completely.

## What leaves your computer?

Screenshots stay on your computer. Glim reads the text and translates it locally first. After that, **Use Google Translate** sends the English text to google for a second translation. This one is on by default! Turn it off under **Lookup** if you want glim to work entirely offline.

**Read in advance** is off by default. For the apps where you turn it on, glim can read subtitles or the text near the pointer before you press a key, so you don't wait for the answer. The same google translate setting applies there too.

## When a word comes out wrong

It will happen. The repository keeps [53 sentences that are easy to misread](tests/idioms.tsv) and I test glim on all of them. Offline it gets 40 right. The other thirteen? I haven't found a good way to fix them yet.

Found another one? Please [report it](https://github.com/clover1417/glim/issues) with the whole sentence, the word you pointed at, and what you expected in Vietnamese. A short example you're comfortable sharing is enough.

## Helping out

Start with [CONTRIBUTING.md](CONTRIBUTING.md). There's also [Build, settings and desktop integration](GUIDE.md) · [What changed](CHANGELOG.md) · [Publishing an update](RELEASING.md) · [Windows desktop tests](tests/desktops/WINDOWS.md)

## License

[GPL 3 or later](LICENSE). Change it however you like. If you pass your version on, its source has to come along.

The dictionary, the models and the libraries come from other people and keep [their own licenses](NOTICE.md).
