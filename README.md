<p align="center">
  <img src="assets/glim.svg" width="160" height="160" alt="">
</p>

<h1 align="center">glim</h1>

<div align="center">

English words in Vietnamese, without the raincoat.

[Download glim](https://github.com/clover1417/glim/releases/latest) · [Install with updates](INSTALL.md) · [Report a problem](https://github.com/clover1417/glim/issues)

![Glim shows ngân hàng for the bank where she deposited cash, then bờ for the bank of the river, with the definition and the whole sentence in Vietnamese](docs/demo.gif)

</div>

Let's say you're reading some argument on the internet and somebody writes that the case is *watertight*. You don't know the word, so you look it up and the dictionary says *kín nước*, which is what you'd say about something that keeps the water out. So now you're sitting there wondering what a raincoat has to do with any of this.

The annoying part is that the dictionary isn't even wrong, because *kín nước* really is one of the meanings. It just never got to see the sentence you found the word in.

So that's why glim reads the whole sentence first and then picks the meaning that fits. If you point at *watertight* and hold **Alt**, it shows you **chặt chẽ**, which is what you'd say about an argument with no holes in it, and then you just let go of the key and keep reading.

In the recording at the top it does the same with *bank*, first the one with your money and then the one next to a river.

## Get glim

There's no release in this repository yet, so these links don't go anywhere for now. In the meantime you can [build it yourself](CONTRIBUTING.md#get-it-running).

| System | Download | Updates |
| --- | --- | --- |
| windows | [x64](https://github.com/clover1417/glim/releases/latest/download/Glim-Windows-x64.zip) · [ARM64](https://github.com/clover1417/glim/releases/latest/download/Glim-Windows-arm64.zip) | [scoop](INSTALL.md#windows) |
| macOS 14+ | [Apple silicon](https://github.com/clover1417/glim/releases/latest/download/Glim-macOS-arm64.zip) · [intel](https://github.com/clover1417/glim/releases/latest/download/Glim-macOS-x86_64.zip) | [homebrew](INSTALL.md#macos) |
| debian, ubuntu, mint | [amd64](https://github.com/clover1417/glim/releases/latest/download/glim-dictionary_amd64.deb) · [arm64](https://github.com/clover1417/glim/releases/latest/download/glim-dictionary_arm64.deb) | [apt](INSTALL.md#linux) |
| arch, cachyos | [Signed repository](INSTALL.md#linux) | [pacman](INSTALL.md#linux) |
| fedora, opensuse | [Signed repository](INSTALL.md#linux) | [dnf or zypper](INSTALL.md#linux) |

On windows, extract the ZIP and open `Glim\bin\glimw.exe`. On a mac, move **Glim.app** to Applications. The mac builds are still experimental and apple hasn't notarized them, so the [first launch](INSTALL.md#macos) takes a few extra steps.

On linux you can leave the downloads alone, because this line installs glim on any of the distros above and keeps it updated:

```sh
curl -fsSL https://raw.githubusercontent.com/clover1417/sweethome/main/setup.sh | sudo bash -s glim-dictionary
```

Then open **Glim** from the application menu or run `glim-dictionary gui`. Every linux desktop has its own way of letting a program read the screen (of course it does), so have a look at the [desktop notes](INSTALL.md#desktop-notes) for yours.

## Try it

Open glim, switch on **Enable lookup**, then point at a word anywhere on the screen and hold **Alt** (**Option** on a mac).

It doesn't matter if you can select the text or not, because glim just reads what's on the screen. So games work too, and even those old PDFs that are really just photos of paper.

Most of the time the first line is all you need. But now and then the answer will surprise you, and then you can keep holding the key and press **F6** to see how it got there. If you want to show somebody, **F8** copies the whole screen with the card on it.

And if Alt already does something in your game, like throwing a grenade, you can change the shortcut just for that game under **Applications**, or pause glim there completely.

## What leaves your computer?

The screenshots stay on your computer. Glim reads the text and translates it locally first, but after that **Use Google Translate** sends the English text to google for a second translation, and this one is on by default! So if you want glim to work entirely offline, turn it off under **Lookup**.

**Read in advance** is off by default. When you turn it on for an app, glim can read subtitles or the text near the pointer before you press a key, so you don't have to wait for the answer. The google translate setting counts there too.

## When a word comes out wrong

It will happen. I keep a list of [53 sentences that are easy to misread](tests/idioms.tsv) and test glim on all of them, and offline it gets 40 right. As for the other thirteen, I haven't found a good way to fix them yet.

So if you find another one, please [report it](https://github.com/clover1417/glim/issues) with the whole sentence, the word you pointed at and what you expected in Vietnamese. If the text is private, a short example like it is enough.

## Helping out

Start with [CONTRIBUTING.md](CONTRIBUTING.md). There's also [Build, settings and desktop integration](GUIDE.md) · [What changed](CHANGELOG.md) · [Publishing an update](RELEASING.md) · [Windows desktop tests](tests/desktops/WINDOWS.md)

## License

[GPL 3 or later](LICENSE), so change it however you like. The only thing is that when you pass your version on, its source has to come along.

The dictionary, the models and the libraries come from other people and keep [their own licenses](NOTICE.md).
