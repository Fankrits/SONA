# Blood Island

A notch / island for the desktop, written in [Blood](https://github.com/anomalyco/blood) with its native `ui` library.
Inspired by [rustyisland](https://github.com/CHEYCKIT/rustyisland) (MIT). No code is copied from it.

## Install

Download the package for your system from
[Releases](https://github.com/Fankrits/blood-island/releases): a setup program or portable zip for
Windows, a `.dmg` for macOS, and `.deb`, `.rpm`, Arch and AppImage packages for Linux. The release
notes say how to install each and what the system asks at first start.

## What it does

- A black island at the top center of the screen, in two shapes: **Notch** (flush with the edge) or **Pill**
  (floating just below it)
- Point at it to open, move away to close, with a spring animation between the two
- **Music:** cover art, title, artist, previous, play/pause, next, and a seek bar you can click or drag.
  While closed it shows the cover and an equalizer that moves while something plays
- **Timer:** 1, 5 and 25 minute presets, pause and reset. The island opens by itself when it ends
- **Settings:** the shape, and **Quit**. The island never takes keyboard focus, so there is no key to close it
- Clicks next to the closed island go to the windows underneath

## Platforms

Desktop only.

| System | Music source | Tried |
|---|---|---|
| Linux (X11) | Any MPRIS player, through `playerctl` (install it) | Yes, on a virtual display with a stand-in player. The `.deb` and AppImage were installed and started on a clean Ubuntu 24.04 |
| Linux (Wayland) | Same as X11 | No. Blood cannot yet pin the window to the top, so the compositor places it |
| Windows 10/11 | Windows media controls, through Windows PowerShell | No. Blood's Windows support is experimental. The code compiles to LLVM IR and the helper script parses |
| macOS 15+ (Apple Silicon) | Anything macOS shows as Now Playing, browsers included, through [mediaremote-adapter](https://github.com/ungive/mediaremote-adapter) | Yes, on a MacBook with a camera notch running macOS 27, with music in Zen Browser |

Linux notes:

- Rounded corners and the shadow need a **compositor**. GNOME, KDE and most desktops have one. On a bare window
  manager run one such as `picom`, or the island sits in a black box.
- Covers that a player keeps on a web server are downloaded with `curl`.
- The packages need glibc 2.35 or later (Ubuntu 22.04, Debian 12, Fedora 36) and a Vulkan driver.
- On Ubuntu 22.04 without a GPU driver, as in some virtual machines, the island stays black: the
  software renderer there cannot draw into a transparent window. Newer releases are fine.

macOS notes:

- On a Mac with a camera notch the closed island is wider than the notch, with the cover on one side and the
  equalizer on the other.
- Apple offers no public way to read Now Playing, so a later macOS could close the door the adapter uses.
  A program built from source, without the app bundle, asks Spotify and Apple Music through AppleScript
  instead, for which macOS asks permission once.

## Build from source

Install Blood (Linux and macOS):

```sh
curl -fsSL https://raw.githubusercontent.com/anomalyco/blood/HEAD/tools/install/install.sh -o install.sh
sh install.sh --version 0.0.25
export PATH="$HOME/.blood/bin:$PATH"
```

On Windows, use `tools/install/install.ps1` from the same repository and follow its
[Windows guide](https://github.com/anomalyco/blood/blob/main/docs/windows-bootstrap.md).

Then, in this folder:

```sh
blood pkg fetch
blood test
blood run island.main
```

On macOS, a run from source controls only Spotify and Apple Music. To control any player, browsers
included, build the adapter (needs CMake) and point the app at it:

```sh
bash packaging/macos/build-adapter.sh dist/adapter
BLOOD_ISLAND_CONTENTS="$PWD/dist/adapter" blood run island.main
```

Linux also needs Clang 18 or later (the UI is C23), a Vulkan driver, `wgpu-native` v29 in
`/usr/local`, and the development packages for Wayland, XCB, xkbcommon, FreeType, HarfBuzz and
Fontconfig. [`packaging/linux/install-deps.sh`](packaging/linux/install-deps.sh) installs them on
Ubuntu 22.04.

## Releasing

CircleCI builds releases, as set out in [`.circleci/config.yml`](.circleci/config.yml).

Set up once:

1. In CircleCI, add this repository as a project.
2. On GitHub, create a fine-grained token for this repository only, with **Contents: Read and write**.
3. In CircleCI, under **Organization Settings** > **Contexts**, create the context
   `blood-island-release` and add the variable `GH_TOKEN` holding that token.

Then, for each release:

1. Set `version` in `app/package.blood`.
2. Push a tag to match, for example `git tag v0.2.0 && git push origin v0.2.0`.

The pipeline builds on Ubuntu 22.04, macOS 15 and Windows Server 2025, installs and starts every
package, and publishes them as a pre-release. Other pushes run nothing. To build and test without
publishing, trigger a pipeline by hand with the parameter `package` set to `true`. macOS minutes
cost the most credits.

## Files it writes

| What | Linux | Windows | macOS |
|---|---|---|---|
| Settings | `~/.config/blood-island/settings.json` | `%APPDATA%\blood-island\settings.json` | `~/Library/Application Support/blood-island/settings.json` |
| Cover cache | `~/.cache/blood-island/` | `%LOCALAPPDATA%\blood-island\` | `~/Library/Caches/blood-island/` |

The settings file holds `{"shape":"notch"}` or `{"shape":"pill"}`. If it is missing or unreadable you get Notch.

## Layout

```
workspace.blood        members and pinned compiler version
core/                  pure logic, no UI or OS access
  timer.blood          countdown state machine
  format.blood         timer and track text
  layout.blood         shapes, sizes, morph and window placement
  visual.blood         equalizer levels, cover cropping, accent colour
  media.blood          track data and the helper line protocol
  settings.blood       settings and their JSON
media/                 now-playing helpers
  bridge.blood         starts the helper, reads reports, sends commands
  linux.blood          playerctl script
  macos.blood          Now Playing script
  windows.blood        PowerShell script
app/                   the desktop program
  res/                 Windows icon
  main.blood           window, clocks, event loop
  model.blood          state, messages, update
  pin.blood            keeps the window centred on macOS
  native/              the C and Objective-C behind it
  store.blood          where the settings file lives
  assets.blood         icon and cover textures
  icons.blood          icon outlines
  theme.blood          colours and sizes
  view/                drawing
    island.blood       the shape, the morph and hover
    collapsed.blood    the closed island
    header.blood       tabs
    music.blood        \
    timer.blood         | one file per tab
    settings.blood     /
    widgets.blood      buttons, seek bar, equalizer, artwork
packaging/             release packages
  icon/                app icon (SVG, and a PNG for macOS)
  linux/               build dependencies, .deb/.rpm/Arch/AppImage, smoke test
  macos/               Info.plist, media adapter, .dmg, smoke test
  windows/             toolchain setup, build, installer, portable zip, smoke test
  ci/                  toolchain download, version, licence notices, publishing
.circleci/config.yml   the release pipeline
tools/gen_icons.py     writes app/icons.blood from the Phosphor SVGs
tools/render_icon.py   writes the app icon files from packaging/icon
.claude/skills/blood   official Blood agent skill (MIT), copied from the 0.0.25 toolchain
```

Third-party licences are in [THIRD_PARTY.md](THIRD_PARTY.md).

## Not built yet

- Battery status, a volume slider and accent or behaviour settings
- Clipboard history
- Notifications and calendar, which need separate work on each system
