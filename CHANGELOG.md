# What changed

## 0.4.3

- Discord draws a capital *I* as a plain line, and glim used to throw it away and cut the sentence there. So *that's not what I mean* came out as if somebody had only written *mean*, and the card said **xấu tính**. It reads the whole line now and says **có ý, định nói**.
- A thin line between two buttons or two table cells isn't read as a letter or mixed into the words next to it anymore.
- On arm64 linux, glim sometimes read a whole paragraph as two random letters. It reads the paragraph now.

## 0.4.2

- Right after the first install, some linux panels showed a pink and black square in the tray until you logged in again. The icon is there from the start now.
- The arm64 linux package was missing the part that draws svg icons. It's in there now.

## 0.4.1

- The package is called `glim-dict` now, because `glim-dictionary` was a lot to type. On linux the terminal command got the same new name.

## 0.4.0

- An adjective can now follow the noun it describes. A *watertight* argument is **chặt chẽ**, and a watertight hull is still **kín nước**.
- *Yesterday*, *today*, *tonight* and *tomorrow* no longer stick to the noun before them. In *at the bank yesterday*, the card underlines **bank** and leaves the day alone.
- The sample card in the settings shows a sentence glim really translated.
- Settings has the full credits for the dictionary data, and each download lists the libraries inside it.
- Windows gets a setup program next to the ZIP.
- There is a build for intel macs.

## 0.3.0 and earlier

See the [published releases](https://github.com/clover1417/glim/releases).
