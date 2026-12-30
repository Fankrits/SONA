# SONA

A notch / island for the desktop, written in [Blood](https://github.com/anomalyco/blood) with its native `ui` library.
Inspired by [rustyisland](https://github.com/CHEYCKIT/rustyisland) (MIT). No code is copied from it.

## Install

Download the package for your system from
[Releases](https://github.com/Fankrits/SONA/releases): a setup program or portable zip for
Windows, a `.dmg` for macOS, and `.deb`, `.rpm`, Arch and AppImage packages for Linux. The release
notes say how to install each and what the system asks at first start.

## What it does

- A black island at the top center of the screen, in two shapes: **Notch** (flush with the edge) or **Pill**
  (floating just below it)
- Point at it to open, move away to close, with a spring animation between the two
- **Music:** cover art, title, artist, previous, play/pause, next, and a seek bar you can click or drag.
  While closed it shows the cover and an equalizer that moves while something plays
- **File shelf** (macOS): drag files onto the island to park them, and drag them out into any app.
  Click one to open it; add files with a panel too
- **AirDrop** (macOS): drop files on the island's AirDrop side, or choose them, and pick a nearby device
- **Agent chat:** talk to OpenCode, Antigravity, Claude Code, Codex, Cursor or an agent you add.
  Replies keep their formatting and code colours, and a change is shown as a diff before you allow
  it (⌘↵ allows it once). ⇧↵ starts a new line, `/` lists the agent's commands, ⇧Tab changes its
  mode, and saved chats can be searched
- **Agent chat attachments:** send up to 10 files with a message. On macOS, drop them on the chat or
  search tab, paste copied files or screenshots with ⌘V, or use the paperclip button. Pictures show
  as thumbnails. In search, ⌘⇧A attaches the selected file, and Enter then asks the agent about what
  is attached
- **Timer:** three presets you can change, pause and reset. The island opens by itself when it ends
- **Settings window:** a page each for general, island, media (which player to follow), timer, file
  shelf, AirDrop and about. On macOS a menu bar item opens it, and the app can start at login
- **Updates** (macOS): the About page checks for new versions and installs them, with
  [Sparkle](https://sparkle-project.org)
- Clicks next to the closed island go to the windows underneath

## Platforms

Desktop only. The file shelf, AirDrop, the menu bar item, launch at login and updating inside the
app are macOS only; the other systems have everything else.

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
sh install.sh --version 0.0.26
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
blood run island.main
```

A run from source has no login item and no updater: those need the app bundle.
`bash packaging/macos/selftest.sh` checks the macOS file drag and drop code without showing a window,
and `bash packaging/ci/helpers-test.sh` the media helpers.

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
   `sona-release` and add the variable `GH_TOKEN` holding that token.
4. Make the key that signs updates, once, on a Mac of yours (done: `Info.plist` has the public one). `bash packaging/macos/build-sparkle.sh dist/sparkle`,
   then `dist/sparkle/bin/generate_keys` keeps the private key in your Keychain and prints the public
   one: put that in `SUPublicEDKey` in [`packaging/macos/Info.plist`](packaging/macos/Info.plist).
5. Create a second context, `sona-sparkle`, with the variable `SPARKLE_ED_PRIVATE_KEY`
   holding the private key: `dist/sparkle/bin/generate_keys -x key.txt` writes it to a file.
   Paste it, then delete the file. Keep the key: without it installed apps refuse new versions.

Then, for each release, on an up-to-date `main`:

```sh
bash packaging/ci/release.sh 0.2.3   # the new version
```

It writes the number into `app/package.blood` and `app/version.blood`, commits, tags `v0.2.3` and
pushes. A tag alone cannot change those files, so do not tag by hand.

The pipeline builds on Ubuntu 22.04, macOS 15 and Windows Server 2025, installs and starts every
package, and publishes them as a GitHub release. It signs the macOS update feed and puts it on the
release named `updates`, which installed apps read. They read it without signing in, so it works only
while the repository is public. Other branch pushes only check, lint and test (on `main`, on macOS
too). To build and test without
publishing, trigger a pipeline by hand with the parameter `package` set to `true`. macOS minutes
cost the most credits.

## Files it writes

| What | Linux | Windows | macOS |
|---|---|---|---|
| Settings | `~/.config/sona/settings.json` | `%APPDATA%\sona\settings.json` | `~/Library/Application Support/sona/settings.json` |
| Cover cache | `~/.cache/sona/` | `%LOCALAPPDATA%\sona\` | `~/Library/Caches/sona/` |
| File shelf | | | `shelf.json` beside the settings |
| Promised files (from Photos, Mail) and pasted images | | | `drops/` beside the settings |

The settings file is JSON; anything missing or unreadable gets its default. The shelf file only lists
paths, so removing a file from the shelf never touches the file itself. The `drops/` folder holds
copies only of files that did not exist before they were dropped or pasted, and when the app starts it
is emptied of those that neither the shelf nor a saved chat points at.

## Layout

```
workspace.blood        members and pinned compiler version
core/                  pure logic, no UI or OS access
  timer.blood          countdown state machine
  shelf.blood          the file shelf and its drop zones
  native.blood         events from the macOS side
  format.blood         timer and track text
  layout.blood         shapes, sizes, morph and window placement
  visual.blood         equalizer levels, cover cropping, accent colour
  media.blood          track data, media source and the helper line protocol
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
  native_events.blood  applies what the macOS side reports
  pin.blood            keeps the window centred on macOS
  desktop.blood        drag and drop, AirDrop, menu bar, login item, updates
  version.blood        the version the About page shows
  native/              the C and Objective-C behind them
  store.blood          the settings, shelf and drops files
  assets.blood         icon, cover and thumbnail textures
  icons.blood          icon outlines
  theme.blood          colours and sizes
  view/                drawing
    island.blood       the shape, the morph and hover
    window.blood       the settings window and its sidebar
    pages.blood        its pages
    shelf.blood        the file shelf and the drop zones
    collapsed.blood    the closed island
    header.blood       tabs
    music.blood        \
    timer.blood         | one file per tab
    settings.blood     /
    widgets.blood      buttons, seek bar, equalizer, artwork
packaging/             release packages
  icon/                app icon (SVG, and a PNG for macOS)
  linux/               build dependencies, .deb/.rpm/Arch/AppImage, smoke test
  macos/               Info.plist, media adapter, Sparkle, .dmg, update feed, tests
  windows/             toolchain setup, build, installer, portable zip, smoke test
  ci/                  toolchain download, version, licence notices, publishing, helper test
.circleci/config.yml   the release pipeline
tools/gen_icons.py     writes app/icons.blood from the Phosphor SVGs
tools/render_icon.py   writes the app icon files from packaging/icon
.claude/skills/blood   official Blood agent skill (MIT), copied from the 0.0.25 toolchain
```

## License

SONA is Copyright (C) 2026 Fankrits, and free software under the
[GNU General Public License, version 3](LICENSE) or later: you may use, change and share it, and
whoever you pass it to gets the same rights, with the source. It comes with no warranty.

Third-party material keeps its own licences, listed in [THIRD_PARTY.md](THIRD_PARTY.md).

## Not built yet

- Battery status, a volume slider and an accent colour of your choice
- The file shelf and AirDrop on Linux and Windows
- Clipboard history
- Notifications and calendar, which need separate work on each system
