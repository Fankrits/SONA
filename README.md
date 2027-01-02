<p align="center">
  <img src="packaging/icon/sona.svg" alt="SONA logo" width="96" height="96">
</p>

<h1 align="center">SONA</h1>

<p align="center">
  A quiet little island at the top of your screen for music, timers, quick file drops, and coding agents.
</p>

<p align="center">
  <a href="https://github.com/Fankrits/SONA/releases/latest"><img src="https://img.shields.io/github/v/release/Fankrits/SONA?style=flat-square&label=release&color=111111" alt="Latest release"></a>
  <img src="https://img.shields.io/badge/platform-macOS%20%7C%20Linux%20%7C%20Windows-111111?style=flat-square" alt="Platforms">
  <a href="https://github.com/anomalyco/blood"><img src="https://img.shields.io/badge/built%20with-Blood-111111?style=flat-square" alt="Built with Blood"></a>
  <a href="LICENSE"><img src="https://img.shields.io/badge/license-GPL--3.0+-111111?style=flat-square" alt="License: GPL-3.0 or later"></a>
</p>

---

SONA sits at the top center of your desktop, stays out of your way while you work, and opens with a spring when you hover over it. It is written in [Blood](https://github.com/anomalyco/blood) using its native `ui` library, and inspired by [rustyisland](https://github.com/CHEYCKIT/rustyisland) (MIT) — no code was copied from it.

## Install

Grab the package for your system from [Releases](https://github.com/Fankrits/SONA/releases):

| System | Package |
|---|---|
| macOS (Apple Silicon, 15+) | `.dmg` |
| Linux | `.deb`, `.rpm`, Arch `.pkg.tar.zst`, or AppImage |
| Windows (10/11) | Setup installer or portable `.zip` |

Each release's notes explain how to install the package and what the OS asks on first launch.

## What it does

On Linux and Windows, read `⌘` below as `Ctrl` and `⌥` as `Alt`.

- **Two shapes:** **Notch** sits flush against the top edge (on MacBooks with a camera notch, it wraps around it). **Pill** floats just below the edge. Clicks beside the closed island pass straight through to whatever is underneath.
- **Agent at a glance:** while the agent works, the logo on the closed island takes the equalizer's place, with light running along it: in the music's colour, or its own white and blue (Settings → Appearance), amber when it waits for your approval, then green when done or red on failure.
- **Music:** cover art, title, artist, playback controls, and a scrubbable seek bar. When closed, it shrinks down to the album cover and a live equalizer.
- **Agent chat:** talk to OpenCode, Antigravity, Claude Code, Codex, Cursor, or any agent you add. Replies render with formatting and syntax-highlighted code. Edits show as a diff before you approve them (`⌘↵` allows once). `⇧↵` adds a newline, `/` opens the agent's commands, and saved chats are searchable. What an agent may do unasked is one choice in Settings, for all of them. It starts as **Allow all**, so agents edit files and run commands without asking; choose **Ask first** to approve each one.
- **Chat attachments:** attach up to 10 files per message: drop files onto the chat or search tab, paste screenshots or copied files with `⌘V`, or click the paperclip. Images show as thumbnails. In search, `⌘⇧A` attaches the highlighted file and Enter asks the agent about it.
- **Search:** find apps and files, open a link, or search the web. Type a sum such as `12*(3+4)`, `200+10%` or `2^10` and Enter copies the answer. `⌥Space` opens it from any app (`Ctrl+Alt+Space` on Linux and Windows).
- **Tabs:** click a tab, or swipe sideways with two fingers on the open island. On a MacBook with a camera notch, Settings → Appearance can move the tab icons below the camera.
- **Timer:** set the time with − and + in 5-minute steps, or pick 5m, 10m, 30m or 1hr, then Start. Pause, reset, or add and take 5 minutes while it runs. The island opens itself when the timer finishes.
- **File shelf:** drag files onto the island to keep them handy, drag them back out into any app, click to open, or add them from a file picker. On macOS, an AirDrop area beside them sends everything on the shelf.
- **Clipboard:** the text and pictures you copy are listed on their own tab; click one to copy it again. Pin the ones to keep after a restart. Only pinned entries are kept after quitting, what an app marks as a password is skipped, and the history can be turned off in Settings. `⌥V` opens and closes it from any app. Every global shortcut can be changed in Settings: click it and press the new keys, or use Reset to go back. Settings says when another action, the system or another app already has the keys. On macOS, to use `⌘Space`, first turn off Spotlight’s shortcut in System Settings → Keyboard → Keyboard Shortcuts.
- **AirDrop** *(macOS)*: drop files onto the AirDrop side of the island (or pick them) and send them to a nearby device.
- **Settings & updates:** a dedicated settings window for general options, island shape, media player selection, timers, clipboard, file shelf, AirDrop (macOS), and about. A menu bar icon (a tray icon on Linux and Windows) opens it, and the installed app can launch at login. From the About page, macOS updates itself with [Sparkle](https://sparkle-project.org); Linux and Windows check GitHub for a newer release and link to its download.

## Platforms

Desktop only. AirDrop and installing updates from inside the app are macOS-only; everything else works on all three.

| System | Music source | Tested? |
|---|---|---|
| macOS 15+ (Apple Silicon) | Anything macOS treats as Now Playing (including browsers) via [mediaremote-adapter](https://github.com/ungive/mediaremote-adapter) | Yes — MacBook with a camera notch running macOS 27, music in Zen Browser |
| Linux (X11) | Any MPRIS player via `playerctl` (install it separately) | Yes — virtual X display with a real player (mpv); `.deb` and AppImage installed and launched on a clean Ubuntu 24.04, and every feature tried on the installed `.deb` |
| Linux (Wayland) | Same as X11 | Not on real hardware yet — tried under headless GNOME Shell, KWin, mutter and sway. SONA runs through XWayland, so the compositor has the last word on where it sits, and shortcuts go through the desktop's portal |
| Windows 10/11 | Windows media controls via PowerShell | Not on real hardware yet — built for Windows and run under Wine; the media script was tested only against stand-in sessions, and Blood's Windows target is still experimental |

**Linux notes**
- On Linux, SONA closes the island's window while nobody is using it, even with Settings open, which gives back most of its memory. A plain copy of the closed island stands in until the pointer or a dragged file reaches it, a shortcut is pressed or what it shows changes, and the equalizer, the agent mark and a countdown keep moving in it. On X11, copying anything but an empty island needs a compositor. On macOS and Windows the window always stays.
- The music helper starts only while a media player is open.
- Rounded corners and shadows need a compositor. GNOME, KDE, and most desktops have one already; on a bare window manager, run something like `picom` or you'll get a black box behind the island.
- Album art hosted on the web and update checks use `curl`.
- The tray icon uses StatusNotifierItem, which KDE, Cinnamon, XFCE and Budgie show; GNOME needs the AppIndicator extension (Ubuntu includes it).
- Choosing files uses the desktop's file chooser, or `zenity` or `kdialog` where it offers none.
- Where the desktop doesn't let apps take global keys, bind `sona --search`, `sona --agent`, `sona --send-agent` or `sona --clipboard` in its keyboard settings.
- Text uses your desktop's default font and one fallback, so emoji and scripts outside your system language may show as boxes, and input methods such as IBus and Fcitx (for Chinese, Japanese or Korean) don't work yet; paste such text instead. Both are limits of Blood's UI on Linux.
- Packages require glibc 2.35+ (Ubuntu 22.04, Debian 12, Fedora 36) and a Vulkan driver.
- On Ubuntu 22.04 without a GPU driver (common in VMs), the island renders black because that version's software renderer can't draw onto a transparent window. Newer releases work fine.

**Windows notes**
- Launch at login is offered in the installed or portable package, not in source runs.

**macOS notes**
- Apple doesn't expose a public API for Now Playing, so a future macOS update could break `mediaremote-adapter`.
- Running from source without the app bundle talks to Spotify and Apple Music via AppleScript instead (macOS will ask permission once).

## Build from source

Install Blood (Linux and macOS):

```sh
curl -fsSL https://raw.githubusercontent.com/anomalyco/blood/HEAD/tools/install/install.sh -o install.sh
sh install.sh --version 0.0.28
export PATH="$HOME/.blood/bin:$PATH"
```

On Windows, use `tools/install/install.ps1` from the same repository and follow the [Windows bootstrap guide](https://github.com/anomalyco/blood/blob/main/docs/windows-bootstrap.md).

Then, from the repository root:

```sh
blood pkg fetch
blood test
blood run island.main
```

On macOS, a source run only controls Spotify and Apple Music. To control any player (including browsers), build the adapter first (requires CMake):

```sh
bash packaging/macos/build-adapter.sh dist/adapter
blood run island.main
```

Login items and Sparkle updates only work inside the packaged `.app`. To run quick checks without launching the UI:

```sh
bash packaging/macos/selftest.sh     # macOS drag-and-drop checks
bash packaging/ci/helpers-test.sh    # media helper script checks
```

### Feature test

[`packaging/features`](packaging/features) drives the built app as a person would — it clicks, types, drags and copies, with stand-ins for the player, the agent, the file chooser and the network — and checks every feature above and every choice in Settings, saving a screenshot of each failure. The stand-in agent speaks each agent's own protocol, so what each may do unasked is checked too. CI runs it on the installed Linux and Windows packages. It does not cover macOS.

On Linux it runs on a virtual desktop of its own:

```sh
bash packaging/linux/feature-test.sh dist/packages/*.deb shots   # Ubuntu 24.04: installs, then tests
python3 packaging/features/run.py PROGRAM --only timer shelf     # some areas, on a build of yours
```

On Windows it runs on the real desktop, so use a CI machine or a throwaway VM, at 100% display scaling: it installs SONA, takes over the pointer and keyboard, and changes a few registry entries, which it puts back. Run `packaging\windows\setup.ps1` once first, for Clang:

```powershell
.\packaging\windows\feature-test.ps1 -Setup (Get-Item dist\packages\*-setup.exe).FullName -Shots shots
```

Linux builds also need Clang 19+ (the UI uses C23 `#embed`), a Vulkan driver, `wgpu-native` v29 in `/usr/local`, and dev headers for Wayland, XCB, xkbcommon, FreeType, HarfBuzz, and Fontconfig. [`packaging/linux/install-deps.sh`](packaging/linux/install-deps.sh) installs them on Ubuntu 22.04. It builds `wgpu-native` from source with Rust (installed first if missing), which leaves the app about 4 MB lighter than the official download ([`build-wgpu.sh`](packaging/linux/build-wgpu.sh)).

## Releasing

CircleCI handles builds and publishing via [`.circleci/config.yml`](.circleci/config.yml).

One-time setup:

1. Add this repository as a project in CircleCI.
2. Create a fine-grained GitHub token scoped to this repo with **Contents: Read and write**.
3. In CircleCI under **Organization Settings > Contexts**, create `sona-release` with `GH_TOKEN` set to that token.
4. Generate the Sparkle signing key on a Mac (already done; the public key is in [`packaging/macos/Info.plist`](packaging/macos/Info.plist)): run `bash packaging/macos/build-sparkle.sh dist/sparkle`, then `dist/sparkle/bin/generate_keys`. Keep the private key safe — installed apps reject updates signed with a different key.
5. Create a second context, `sona-sparkle`, with `SPARKLE_ED_PRIVATE_KEY` set to the output of `dist/sparkle/bin/generate_keys -x key.txt`. Delete `key.txt` once it's pasted.

For each new version, on an up-to-date `main`:

```sh
bash packaging/ci/release.sh 0.2.3
```

That script updates `app/package.blood` and `app/version.blood`, commits, tags `v0.2.3`, and pushes. Don't tag by hand — a bare tag won't bump those two files.

The pipeline builds on Ubuntu 22.04, macOS 15, and Windows Server 2025, installs and smoke-tests each package, runs the feature test on the Linux and Windows ones (on Windows a failure only warns, until it has passed there once), and publishes them as a GitHub release. You can set or toggle **Latest** / **Pre-release** from GitHub at any time. The signed macOS update feed lives on its own `updates` release so installed apps can fetch it without signing in (which requires a public repo). Regular branch pushes only check, lint, and test (including macOS on `main`). To test packaging without publishing, trigger the pipeline manually with `package` set to `true`.

## Files it writes

| What | Linux | Windows | macOS |
|---|---|---|---|
| Settings | `~/.config/sona/settings.json` | `%APPDATA%\sona\settings.json` | `~/Library/Application Support/sona/settings.json` |
| Cover cache | `~/.cache/sona/` | `%LOCALAPPDATA%\sona\` | `~/Library/Caches/sona/` |
| File shelf | `shelf.json` beside `settings.json` | same | same |
| Clipboard | `clipboard.json` (pinned entries) and `clips/` (pictures) beside `settings.json` | same | same |
| Saved chats | `agent_history.json` beside `settings.json` | same | same |
| Promised files & pasted images | `drops/` beside `settings.json` | same | same |
| Launch at login | `~/.config/autostart/io.github.fankrits.sona.desktop` | `SONA` under the user's `Run` registry key | macOS login items |

`settings.json` falls back to defaults for any missing or unreadable field. `shelf.json` only stores file paths, so removing an item from the shelf never deletes the original file. `drops/` holds copies of files that didn't already exist on disk (like images pasted or dragged from Photos and Mail); on startup, anything not referenced by the shelf or a saved chat is cleaned up.

## Project layout

```text
workspace.blood        workspace members and pinned Blood version
core/                  pure logic, no UI or OS access (timer, shelf, layout,
                       settings, media protocol, ACP chat, diff, search, wrap)
media/                 now-playing helper scripts (macOS, Linux, Windows) and bridge
app/                   desktop app, state/update model, store, theme, icons, logo,
                       views (app/view/) and native code (app/native/: the macOS
                       .m files, linux/, windows/ and common/)
packaging/             app icons, platform installers, Sparkle/adapter scripts, CI
                       scripts and the feature test (features/)
.circleci/config.yml   release pipeline
tools/                 icon generators (gen_icons.py, render_icon.py)
.claude/skills/blood   Blood language skill (MIT, from toolchain 0.0.25)
```

## Not built yet

- Battery status and volume slider
- Notifications and calendar integration

## License

SONA is Copyright (C) 2026 Fankrits and licensed under the [GNU General Public License v3.0](LICENSE) or later. You're free to use, modify, and share it under the same terms, with source included. No warranty.

Third-party licenses are listed in [THIRD_PARTY.md](THIRD_PARTY.md).
