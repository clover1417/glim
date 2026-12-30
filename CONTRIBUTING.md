# Contributing to Glim

The most useful thing you can send is one sentence. If Glim picked the wrong meaning, [open an issue](https://github.com/clover1417/glim/issues) with the whole sentence, the word you pointed at and what you'd say in Vietnamese. You don't need to know any code, and those sentences teach me more than most patches.

## Get it running

```sh
sudo sh tests/desktops/packages.sh libraries
make
make test
```

The first line installs what the build needs on Arch, Fedora, openSUSE Tumbleweed, Debian 13 and Ubuntu 26.04. On Arch it updates the whole system too. Somewhere else, look at the [full list](GUIDE.md#linux-with-current-libraries). The first build downloads the dictionary and the translation model.

`make` leaves your installed Glim alone. To try your own build on the desktop:

```sh
build/glim serve --replace
```

It takes over from the running one and keeps your recent words. To go back, start the installed one the same way.

## Where a word goes

You hold the key, and in a fraction of a second it passes through these:

1. [accessible.cpp](src/accessible.cpp) asks the app for its text. If the app won't say, [recognizers.cpp](src/recognizers.cpp) reads the pixels.
2. [offline.cpp](src/offline.cpp) translates the sentence on your computer and finds which Vietnamese word belongs to the one under the pointer. [network.cpp](src/network.cpp) is the engine that runs the model.
3. [lexicon.cpp](src/lexicon.cpp) looks up the dictionary, and [meaning.cpp](src/meaning.cpp) picks the sense that fits.
4. [card.cpp](src/card.cpp) draws it next to the word.

Every desktop has its own way to hide the pointer and the keys from other programs. Those live in [src/desktop/](src/desktop).

## Before you send a change

- Run `make test`.
- Changed how a meaning is picked? Try it on more than the sentence you started with. Fixing one word by breaking three others is easy, and nobody notices the three. Add your sentence to [idioms.tsv](tests/idioms.tsv), with the answers you'd accept.
- Never add a rule for a single word. If *watertight* comes out wrong, find out why, because a hundred others are wrong for the same reason.
- Changed something for one desktop? Say which desktop and version you tried it on. The [desktop tests](tests/desktops) run on GitHub for the ones you don't have.
- Something visible changed? Add a before and an after picture. If it's the card, [record the demo again](GUIDE.md#development) too.

## What shouldn't change

- **Nothing happens until the key is held**, unless someone turned on **Read in advance** for that app.
- **Pictures of the screen never leave the computer.** Text only goes to Google while **Use Google Translate** is on.
- **It works without internet.**
- **It gets out of the way.** Let go and the card is gone. No clicks, no focus stolen from the game.
- **Password managers stay excluded** until the person says otherwise.

The dictionary and other language data come from people who shared their work. Keep their names in [NOTICE.md](NOTICE.md) when you touch it.
