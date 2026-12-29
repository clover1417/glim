# Installing Glim and getting updates

Set this up once and your package manager picks up new releases. Quit Glim before updating, then open it again. Your settings live outside the installation folder.

The addresses below still say `glim-dictionary`. That was a separate page for downloads, and version 0.3.0 lives there. The next version comes out here, and the old addresses get it too.

If you prefer a [direct download](https://github.com/clover1417/glim-dictionary/releases/latest), replace the previous installation when you update. To hear about new builds, choose **Watch > Custom > Releases** at the top of [this repository](https://github.com/clover1417/glim).

## Windows

With [Scoop](https://scoop.sh/) installed, run this in PowerShell:

```powershell
scoop bucket add glim https://github.com/clover1417/glim-dictionary
scoop install glim/glim-dictionary
```

Open **Glim** from Start. To get the latest release, run `scoop update` to refresh the bucket, then `scoop update glim-dictionary`.

For the portable version, extract the entire Windows ZIP and open `Glim\bin\glimw.exe`. Keep the surrounding folders with it. Choose x64 for Intel and AMD PCs, or ARM64 for Windows on Arm.

## macOS

This release runs on Apple silicon with macOS 14 or later. With [Homebrew](https://brew.sh/), run:

```sh
brew tap clover1417/glim-dictionary https://github.com/clover1417/glim-dictionary
brew install --cask clover1417/glim-dictionary/glim-dictionary
```

Run `brew update` and then `brew upgrade --cask glim-dictionary`. For a direct install, unzip the Mac download and drag **Glim.app** into Applications.

These builds are ad hoc signed and have no Apple notarization. macOS may block the first launch. [Apple explains the warning and the options for opening a trusted download.](https://support.apple.com/en-us/102445)

Glim needs permission to read the window under your pointer. In **System Settings > Privacy & Security**, allow Glim under **Screen & System Audio Recording**, then reopen Glim. Accessibility permission lets Glim ask compatible apps for the exact text. [Apple’s screen capture settings](https://support.apple.com/guide/mac-help/control-access-to-screen-and-system-audio-recording-mchld6aa7d23/mac)

## Linux

The package and terminal command are `glim-dictionary`. Arch already uses `glim` for [a different application](https://archlinux.org/packages/extra/x86_64/glim/). Look for **Glim** in your application menu.

The Linux signing key fingerprint is `7D2E A9B1 09AA 2F88 BCB8 A5CC 8DA9 979C 3F77 576C`. All three feeds carry separate x86-64 and ARM64 packages.

### Debian, Ubuntu and Linux Mint

```sh
sudo curl -fsSL https://raw.githubusercontent.com/clover1417/glim-dictionary/main/glim.sources -o /etc/apt/sources.list.d/glim.sources
sudo apt update
sudo apt install glim-dictionary
```

The source file includes the key for this feed. Use APT 2.4 or newer. Glim updates with `sudo apt update && sudo apt upgrade`.

### Arch and CachyOS

```sh
curl -fsSL https://raw.githubusercontent.com/clover1417/glim-dictionary/main/glim.asc -o glim.asc
sudo pacman-key --add glim.asc
sudo pacman-key --lsign-key 7D2EA9B109AA2F88BCB8A5CC8DA9979C3F77576C
printf '[glim-%s]\nSigLevel = Required\nServer = https://github.com/clover1417/glim-dictionary/releases/latest/download\n' "$(uname -m)" | sudo tee /etc/pacman.d/glim.conf
grep -qxF 'Include = /etc/pacman.d/glim.conf' /etc/pacman.conf || echo 'Include = /etc/pacman.d/glim.conf' | sudo tee -a /etc/pacman.conf
sudo pacman -Syu glim-dictionary
```

Future updates arrive with `sudo pacman -Syu`. This is a signed binary repository. You can use it without an AUR helper.

### Fedora

```sh
sudo curl -fsSL https://raw.githubusercontent.com/clover1417/glim-dictionary/main/rpm/glim.repo -o /etc/yum.repos.d/glim.repo
sudo dnf install glim-dictionary
```

Check the fingerprint above when DNF asks about the key. Update Glim with `sudo dnf upgrade --refresh glim-dictionary`.

### openSUSE

```sh
sudo curl -fsSL https://raw.githubusercontent.com/clover1417/glim-dictionary/main/rpm/glim.repo -o /etc/zypp/repos.d/glim.repo
sudo zypper refresh
sudo zypper install glim-dictionary
```

Check the same fingerprint. Update Glim with `sudo zypper refresh glim-dictionary && sudo zypper update glim-dictionary`.

## Desktop notes

* **Linux:** Glim reads X11 windows and supports native Wayland on Plasma 6, GNOME 46+, Hyprland 0.56+ with Lua, Sway 1.7+, niri 25.08+, COSMIC 1.0+ and labwc 0.8.2+. On other Wayland desktops it can usually read only XWayland windows.
* **GNOME:** Log out and back in after the first launch so GNOME can load Glim’s extension.
* **COSMIC:** In Settings, open Applications, then X11 applications compatibility. Set Global shortcuts in X11 applications to Modifiers.
* **Windows:** If a game uses exclusive full screen, switch to borderless. Elevated windows can also prevent lookup.
* **Mac:** Hold Option for lookup. If the function keys adjust brightness or play media, hold Fn as well when pressing F6 or F8.
