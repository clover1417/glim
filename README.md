<p align="center">
  <img src="assets/glim.svg" width="160" height="160" alt="">
</p>

<h1 align="center">Glim</h1>

<div align="center">

Point at an English word and see what it means in Vietnamese, in the sentence you're reading.

[Download Glim](https://github.com/clover1417/glim-dictionary/releases/latest) · [Install with updates](INSTALL.md) · [Report a problem](https://github.com/clover1417/glim/issues)

![Glim shows ngân hàng for the bank where she deposited cash, then bờ for the bank of the river, with the definition and the whole sentence in Vietnamese](docs/demo.gif)

</div>

You're halfway through an argument somebody wrote on the internet, and it's a good one. The points are stacking up, you're nodding along, and then comes the sentence that's supposed to settle it: the case is *watertight*. You don't know that word. Fair enough, that's what dictionaries are for. You look it up, and your dictionary says *kín nước*, which means that water can't get in.

So now there's a raincoat in the courtroom.

The annoying part is that the dictionary isn't wrong. *Kín nước* is exactly what you want to hear about a raincoat, or a boat, or a lunch box with soup in it. It just never saw the sentence. It got one word, alone, with no idea where you'd found it, and it did its best.

Glim looks up English words in Vietnamese, and it reads the sentence first. Point at *watertight* and hold **Alt**, and you'll see **chặt chẽ** beside the word, which is what you'd say about an argument with no holes in it. Let go and keep reading. You're still on the same line, nobody opened a new tab, and the raincoat has left the building.

That's *bank* in the picture up there, once with money and once with a river, because every dictionary has to face the bank question sooner or later.

## Get Glim

| System | Download | Updates |
| --- | --- | --- |
| Windows | [x64](https://github.com/clover1417/glim-dictionary/releases/latest/download/Glim-Windows-x64.zip) · [ARM64](https://github.com/clover1417/glim-dictionary/releases/latest/download/Glim-Windows-arm64.zip) | [Scoop](INSTALL.md#windows) |
| macOS 14+, Apple silicon | [Apple silicon](https://github.com/clover1417/glim-dictionary/releases/latest/download/Glim-macOS-arm64.zip) | [Homebrew](INSTALL.md#macos) |
| Debian, Ubuntu, Mint | [amd64](https://github.com/clover1417/glim-dictionary/releases/latest/download/glim-dictionary_amd64.deb) · [arm64](https://github.com/clover1417/glim-dictionary/releases/latest/download/glim-dictionary_arm64.deb) | [APT](INSTALL.md#debian-ubuntu-and-linux-mint) |
| Arch, CachyOS | [Signed repository](INSTALL.md#arch-and-cachyos) | pacman |
| Fedora, openSUSE | [Signed repository](https://github.com/clover1417/glim-dictionary/blob/main/rpm/glim.repo) | [DNF](INSTALL.md#fedora) · [Zypper](INSTALL.md#opensuse) |

These are version 0.3.0, from the page where the downloads used to live. Glim is moving house, and the next version comes out in this repository.

On Windows, extract the ZIP and open `Glim\bin\glimw.exe`. On a Mac, move **Glim.app** to Applications. The Mac builds are experimental and have no Apple notarization, so the first time you open it your Mac will have some questions. The answers are under [first launch and screen permissions](INSTALL.md#macos).

On Linux, open **Glim** from the application menu or run `glim-dictionary gui`. Every Linux desktop has its own opinion about who gets to look at the screen, so there are [desktop notes](INSTALL.md#desktop-notes) for Wayland, XWayland and X11.

## Try it

Open Glim and switch on **Enable lookup**. That's the whole setup.

Now go and point at something you could never look up before. Glim reads what's on the screen, so it doesn't matter whether you can select the text. A line of dialogue in a game, two seconds before the character says something else. A scanned page in a PDF that's really just a photograph of a book, pretending. Point at the word, hold **Alt**, and there it is. On a Mac, hold **Option** instead of Alt.

Most of the time the first line is all you need, and you let go and forget Glim was there. But sometimes it says something surprising, and you want to know how it got that idea. Keep holding the key and press **F6**, and it shows you its work: the sentence it read, the part of speech, and a definition and pronunciation when it has them. **F8** copies the whole screen with the card on it, for when you need to show somebody.

And if Alt already does something in your game, like throwing a grenade, change the shortcut just for that game under **Applications**. You can also pause Glim in individual apps.

## What leaves your computer?

A program that reads your screen should answer this one before you have to ask.

Screenshots stay on your computer. Glim reads the text and translates it right here first. After that, **Use Google Translate** sends the English text to Google for a second translation, and you should know that this one is on by default. Turn it off under **Lookup** and Glim works entirely offline.

**Read in advance** is off by default. If you turn it on for an app, Glim can read subtitles or the text near the pointer before you press a key, so the answer is ready when you are. The same Google Translate setting applies there too.

## When a word comes out wrong

It will. English has a lot of words, and some of them are only pretending to mean what they mean.

The repository keeps [53 sentences that are easy to misread](tests/idioms.tsv), and I test Glim on all of them. Working offline, it gives the expected word in 40. The other thirteen are sitting there, looking at me, waiting for a better idea.

If you catch one, please [report the lookup](https://github.com/clover1417/glim/issues). One word on its own is hard to diagnose, and you've just read a whole page about why. So include the sentence, the word you pointed at, and what you expected in Vietnamese. A short example you're comfortable sharing is enough.

## Working on Glim

If you'd like to help, start with [how to help](CONTRIBUTING.md). Everything else is one step further in: [Build, settings and desktop integration](GUIDE.md) · [What changed](CHANGELOG.md) · [Publishing an update](RELEASING.md) · [Windows desktop tests](tests/desktops/WINDOWS.md)

## License

[GPL 3 or later](LICENSE). Use it, take it apart, change it. If you pass your version on, pass on its source too.

The dictionary, the models and the libraries come from other people and keep [their own licenses](NOTICE.md).
