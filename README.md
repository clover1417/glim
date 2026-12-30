<p align="center">
  <img src="assets/glim.svg" width="160" height="160" alt="">
</p>

<h1 align="center">Glim</h1>

<div align="center">

English words in Vietnamese, without the raincoat.

[Download Glim](https://github.com/clover1417/glim/releases/latest) · [Install with updates](INSTALL.md) · [Report a problem](https://github.com/clover1417/glim/issues)

![Glim shows ngân hàng for the bank where she deposited cash, then bờ for the bank of the river, with the definition and the whole sentence in Vietnamese](docs/demo.gif)

</div>

You're halfway through an argument somebody wrote on the internet, and it's a good one. The points are stacking up, you're nodding along, and then comes the sentence that's supposed to settle it: the case is *watertight*. You don't know that word. Fair enough, that's what dictionaries are for. You look it up, and your dictionary says *kín nước*, which means that water can't get in.

So now there's a raincoat in the courtroom.

The annoying part is that the dictionary isn't wrong. *Kín nước* is exactly what you want to hear about a raincoat, or a boat, or a lunch box with soup in it. It only got the one word, and the meaning was in the rest of the sentence.

Glim looks up English words in Vietnamese, and it reads the sentence first. Point at *watertight* and hold **Alt**, and you'll see **chặt chẽ** beside the word, which is what you'd say about an argument with no holes in it. Let go of the key and keep reading, you're still on the same line.

The recording at the top does it with *bank*, once with money and once with a river.

## Get Glim

There's no release in this repository yet, so these links go nowhere for now. [Building it yourself](CONTRIBUTING.md#get-it-running) works.

| System | Download | Updates |
| --- | --- | --- |
| Windows | [x64](https://github.com/clover1417/glim/releases/latest/download/Glim-Windows-x64.zip) · [ARM64](https://github.com/clover1417/glim/releases/latest/download/Glim-Windows-arm64.zip) | [Scoop](INSTALL.md#windows) |
| macOS 14+ | [Apple silicon](https://github.com/clover1417/glim/releases/latest/download/Glim-macOS-arm64.zip) · [Intel](https://github.com/clover1417/glim/releases/latest/download/Glim-macOS-x86_64.zip) | [Homebrew](INSTALL.md#macos) |
| Debian, Ubuntu, Mint | [amd64](https://github.com/clover1417/glim/releases/latest/download/glim-dictionary_amd64.deb) · [arm64](https://github.com/clover1417/glim/releases/latest/download/glim-dictionary_arm64.deb) | [APT](INSTALL.md#linux) |
| Arch, CachyOS | [Signed repository](INSTALL.md#linux) | [pacman](INSTALL.md#linux) |
| Fedora, openSUSE | [Signed repository](INSTALL.md#linux) | [DNF or Zypper](INSTALL.md#linux) |

On Windows, extract the ZIP and open `Glim\bin\glimw.exe`. On a Mac, move **Glim.app** to Applications. The Mac builds are experimental and aren't notarized by Apple, so the first launch takes a few extra steps. They're under [first launch and screen permissions](INSTALL.md#macos).

On Linux, open **Glim** from the application menu or run `glim-dictionary gui`. Reading the screen works differently on each Linux desktop, so check the [desktop notes](INSTALL.md#desktop-notes) for Wayland, XWayland and X11.

## Try it

Open Glim and switch on **Enable lookup**. Then point at a word anywhere on the screen and hold **Alt**, or **Option** on a Mac.

Glim reads what's on the screen, so the text doesn't have to be selectable. It works on a line of dialogue in a game, and on an old PDF where every page is really a scanned photo.

Most of the time the first line is all you need. When the answer surprises you, keep holding the key and press **F6**. That shows the sentence Glim read, the part of speech, and a definition and pronunciation when it has them. **F8** copies the whole screen with the card on it, if you want to show somebody.

If Alt already does something in your game, like throwing a grenade, you can change the shortcut for that game under **Applications**, or pause Glim there completely.

## What leaves your computer?

Screenshots stay on your computer. Glim reads the text and translates it locally first. After that, **Use Google Translate** sends the English text to Google for a second translation, and this one is on by default. Turn it off under **Lookup** and Glim works entirely offline.

**Read in advance** is off by default. If you turn it on for an app, Glim can read subtitles or the text near the pointer before you press a key, so the answer is ready when you are. The same Google Translate setting applies there too.

## When a word comes out wrong

It will happen. The repository keeps [53 sentences that are easy to misread](tests/idioms.tsv), and I test Glim on all of them. Working offline, it gets 40 of them right. I haven't found a good way to fix the other thirteen yet.

If you find another one, please [report it](https://github.com/clover1417/glim/issues). Include the whole sentence, the word you pointed at, and what you expected in Vietnamese. A short example you're comfortable sharing is enough.

## Helping out

Start with [CONTRIBUTING.md](CONTRIBUTING.md). There's also [Build, settings and desktop integration](GUIDE.md) · [What changed](CHANGELOG.md) · [Publishing an update](RELEASING.md) · [Windows desktop tests](tests/desktops/WINDOWS.md)

## License

[GPL 3 or later](LICENSE). You can change it, and if you pass your version on, pass on its source too.

The dictionary, the models and the libraries come from other people and keep [their own licenses](NOTICE.md).
