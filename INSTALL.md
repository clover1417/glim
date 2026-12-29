# Installing Glim and getting updates

Set this up once and your package manager picks up new releases. Quit Glim before updating, then open it again. Your settings live outside the installation folder.

Glim's packages come from [sweethome](https://github.com/clover1417/sweethome), the one repository all my apps share. Add it once and the others are an install away too, if you ever get curious. The package is called `glim-dictionary` everywhere, and there's a story behind that [under Linux](#linux).

If you prefer a [direct download](https://github.com/clover1417/glim/releases/latest), replace the previous installation when you update. To hear about new builds, choose **Watch > Custom > Releases** at the top of [this repository](https://github.com/clover1417/glim).

## Windows

With [Scoop](https://scoop.sh/) installed, run this in PowerShell:

```powershell
scoop bucket add sweethome https://github.com/clover1417/sweethome
scoop install sweethome/glim-dictionary
```

Open **Glim** from Start. To get the latest release, run `scoop update` to refresh the bucket, then `scoop update glim-dictionary`.

For the portable version, extract the entire Windows ZIP and open `Glim\bin\glimw.exe`. Keep the surrounding folders with it. Choose x64 for Intel and AMD PCs, or ARM64 for Windows on Arm.

## macOS

This release runs on Apple silicon with macOS 14 or later. With [Homebrew](https://brew.sh/), run:

```sh
brew tap clover1417/sweethome https://github.com/clover1417/sweethome
brew install --cask glim-dictionary
```

Run `brew update` and then `brew upgrade --cask glim-dictionary`. For a direct install, unzip the Mac download and drag **Glim.app** into Applications.

These builds are ad hoc signed and have no Apple notarization. macOS may block the first launch. [Apple explains the warning and the options for opening a trusted download.](https://support.apple.com/en-us/102445)

Glim needs permission to read the window under your pointer. In **System Settings > Privacy & Security**, allow Glim under **Screen & System Audio Recording**, then reopen Glim. Accessibility permission lets Glim ask compatible apps for the exact text. [Apple’s screen capture settings](https://support.apple.com/guide/mac-help/control-access-to-screen-and-system-audio-recording-mchld6aa7d23/mac)

## Linux

The package and terminal command are `glim-dictionary`. I wanted `glim`, but Arch already has [a different application](https://archlinux.org/packages/extra/x86_64/glim/) under that name, and it was there first. In your application menu it's still plain **Glim**.

```sh
curl -fsSL https://raw.githubusercontent.com/clover1417/sweethome/main/setup.sh | sudo bash
```

That adds the repository and its signing key for apt, dnf, zypper or pacman, on x86-64 and ARM64. It installs nothing by itself. The only key it accepts is `7D2E A9B1 09AA 2F88 BCB8 A5CC 8DA9 979C 3F77 576C`, and [sweethome's page](https://github.com/clover1417/sweethome#moving-in-on-linux) explains what the script does before you hand it your root password.

| System | Install | Update |
| --- | --- | --- |
| Debian, Ubuntu, Mint | `sudo apt install glim-dictionary` | `sudo apt update && sudo apt upgrade` |
| Fedora | `sudo dnf install glim-dictionary` | `sudo dnf upgrade` |
| openSUSE | `sudo zypper install glim-dictionary` | `sudo zypper update` |
| Arch, CachyOS | `sudo pacman -Syu glim-dictionary` | `sudo pacman -Syu` |

APT has to be 2.4 or newer.

### If you installed 0.3.0

Version 0.3.0 came from a repository of its own, and that one is gone. Run the setup line above once. It finds the old entry, puts sweethome in its place, and your next update brings the new Glim. On a Mac or with Scoop, remove the old tap or bucket and add the new one:

```sh
brew uninstall --cask glim-dictionary
brew untap clover1417/glim-dictionary
```

```powershell
scoop uninstall glim-dictionary
scoop bucket rm glim
```

Your settings live somewhere else, so they'll still be there afterwards.

## Desktop notes

* **Linux:** Glim reads X11 windows and supports native Wayland on Plasma 6, GNOME 46+, Hyprland 0.56+ with Lua, Sway 1.7+, niri 25.08+, COSMIC 1.0+ and labwc 0.8.2+. On other Wayland desktops it can usually read only XWayland windows.
* **GNOME:** Log out and back in after the first launch so GNOME can load Glim’s extension.
* **COSMIC:** In Settings, open Applications, then X11 applications compatibility. Set Global shortcuts in X11 applications to Modifiers.
* **Windows:** If a game uses exclusive full screen, switch to borderless. Elevated windows can also prevent lookup.
* **Mac:** Hold Option for lookup. If the function keys adjust brightness or play media, hold Fn as well when pressing F6 or F8.
