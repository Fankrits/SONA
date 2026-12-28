# Blood Island

A notch / island for the desktop, written in [Blood](https://github.com/anomalyco/blood) with its native `ui` library.
Inspired by [rustyisland](https://github.com/CHEYCKIT/rustyisland) (MIT). No code is copied from it.

## What it does

- A black island at the top center of the screen, in two shapes: **Notch** (flush with the edge) or **Pill**
  (floating just below it)
- Point at it to open, move away to close, with a spring animation between the two
- **Music:** cover art, title, artist, previous, play/pause, next, and a seek bar you can click or drag.
  While closed it shows the cover and an equalizer that moves while something plays
- **Timer:** 1, 5 and 25 minute presets, pause and reset. The island opens by itself when it ends
- **Clock**
- **Settings:** the shape, and **Quit**. The island never takes keyboard focus, so there is no key to close it
- Clicks next to the closed island go to the windows underneath

## Platforms

Desktop only.

| System | Music source | Tried |
|---|---|---|
| Linux (X11) | Any MPRIS player, through `playerctl` (install it) | Yes, on a virtual display with a stand-in player |
| Linux (Wayland) | Same as X11 | No. Blood cannot yet pin the window to the top, so the compositor places it |
| Windows 10/11 | Windows media controls, through Windows PowerShell | No. Blood's Windows support is experimental. The code compiles to LLVM IR and the helper script parses |
| macOS 15+ (Apple Silicon) | Spotify and Apple Music only, through AppleScript | No. The code compiles to LLVM IR. The helper's shell logic runs under bash 3.2 with a stand-in `osascript` |

Linux notes:

- Rounded corners and the shadow need a **compositor**. GNOME, KDE and most desktops have one. On a bare window
  manager run one such as `picom`, or the island sits in a black box.
- Covers that a player keeps on a web server are downloaded with `curl`.

macOS asks once for permission to control the music app.

## Run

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
blood test
blood run island.main
```

Linux also needs Clang 19+ (`BLOOD_CC=clang-19`), a Vulkan driver, `wgpu-native` v29 in `/usr/local`, and the
development packages for Wayland, XCB, xkbcommon, FreeType, HarfBuzz and Fontconfig.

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
  format.blood         clock and timer text
  layout.blood         shapes, sizes, morph and window placement
  visual.blood         equalizer levels, cover cropping, accent colour
  media.blood          track data and the helper line protocol
  settings.blood       settings and their JSON
media/                 now-playing helpers
  bridge.blood         starts the helper, reads reports, sends commands
  linux.blood          playerctl script
  macos.blood          AppleScript script
  windows.blood        PowerShell script
app/                   the desktop program
  main.blood           window, clocks, event loop
  model.blood          state, messages, update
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
    clock.blood         |
    settings.blood     /
    widgets.blood      buttons, seek bar, equalizer, artwork
tools/gen_icons.py     writes app/icons.blood from the Phosphor SVGs
.claude/skills/blood   official Blood agent skill (MIT), copied from the 0.0.25 toolchain
```

Third-party licences are in [THIRD_PARTY.md](THIRD_PARTY.md).

## Not built yet

- Battery status, a volume slider and accent or behaviour settings
- Clipboard history
- Notifications and calendar, which need separate work on each system
