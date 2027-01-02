<p align="center">
  <img src="packaging/icon/sona.svg" alt="SONA logo" width="96" height="96">
</p>

<h1 align="center">SONA</h1>
<p align="center">
  <a href="https://github.com/Fankrits/SONA/releases/latest" target="_blank">
    <img alt="Version" src="https://img.shields.io/badge/version-0.5.0-blue.svg" />
  </a>
  <img alt="Platforms" src="https://img.shields.io/badge/platform-macOS%20%7C%20Linux%20%7C%20Windows-blue.svg" />
  <img alt="Blood" src="https://img.shields.io/badge/Blood-0.0.28-blue.svg" />
  <a href="LICENSE" target="_blank">
    <img alt="License: GPL-3.0+" src="https://img.shields.io/github/license/Fankrits/SONA" />
  </a>
</p>

> A lightweight desktop notch / pill island for music, timers, file drops, clipboard history, search, and coding agents. Built with [Blood](https://github.com/anomalyco/blood) and its native `ui` library.

## Install

Download the latest package from [Releases](https://github.com/Fankrits/SONA/releases/latest):

| System | Package |
|---|---|
| macOS 15+ (Apple Silicon) | `.dmg` |
| Linux (glibc 2.35+, Vulkan) | `.deb`, `.rpm`, Arch `.pkg.tar.zst`, or AppImage |
| Windows 10/11 | Setup installer or portable `.zip` |

Each release's notes explain first-launch permissions and platform requirements.

## Features

On Linux and Windows, read `⌘` as `Ctrl` and `⌥` as `Alt`.

- **Notch & Pill shapes:** Notch sits flush against the top edge (wraps around the camera notch on MacBooks). Pill floats just below it. Clicks beside the closed island pass through.
- **Agent at a glance:** While an agent works, its animated logo replaces the equalizer—matching the music's color or white/blue, amber when waiting for approval, green when done, red on failure.
- **Music:** Cover art, title, artist, playback controls, and a scrubbable seek bar. Shrinks to cover art and a live equalizer when closed.
- **Agent chat:** Works with OpenCode, Antigravity, Claude Code, Codex, Cursor, or custom ACP agents. Renders markdown, syntax-highlighted code, and approval diffs (`⌘↵` allows once, `⇧↵` adds a newline, `/` opens commands). Saved chats are searchable. Permission mode defaults to **Allow all** and can be switched to **Ask first** in Settings.
- **Chat attachments:** Attach up to 10 files via drag-and-drop, `⌘V` paste, or the paperclip button. In search, `⌘⇧A` attaches the highlighted file.
- **Search:** Powered by [switchblade](https://github.com/anomalyco/switchblade)'s matcher—supports acronyms, abbreviations, typo tolerance, multi-word ranking, URL/domain detection, and inline math (`12*(3+4)`, `200+10%`, `2^10`). Global shortcut: `⌥Space` (`Ctrl+Alt+Space` on Linux/Windows).
- **Tabs & gestures:** Click tabs or swipe sideways with two fingers on the open island. On notched MacBooks, Settings → Appearance can place tab icons below the camera.
- **Timer:** 5-minute steps or quick presets (5m, 10m, 30m, 1hr). Opens automatically when finished.
- **File shelf & AirDrop *(macOS)*:** Drag files in/out, click to open, or pick from disk. On macOS, AirDrop sits beside the shelf.
- **Clipboard:** Text and image history with pinning across restarts. Passwords marked concealed are skipped. Global shortcut: `⌥V`. All shortcuts are customizable in Settings.
- **Settings & updates:** Dedicated settings window accessible from the menu bar / tray icon. Supports launch at login, automatic updates via [Sparkle](https://sparkle-project.org) on macOS, and GitHub release checks on Linux and Windows.

## Platform notes

| System | Music source | Status |
|---|---|---|
| macOS 15+ (Apple Silicon) | Any Now Playing source via [mediaremote-adapter](https://github.com/ungive/mediaremote-adapter) | Tested on MacBook with camera notch |
| Linux (X11) | MPRIS via `playerctl` | Tested on Ubuntu 24.04 |
| Linux (Wayland) | MPRIS via `playerctl` | Tested headless (GNOME, KWin, mutter, sway) via XWayland |
| Windows 10/11 | Windows media controls (PowerShell) | Tested under Wine; Blood's Windows target is experimental |

- **Linux:** Closes the GPU window while idle (even with Settings open) using a lightweight X11 stand-in, keeping animations running and reducing idle memory. The media helper runs only while a player is on the session bus. Requires a compositor for rounded corners/shadows, `curl` for web cover art and update checks, and StatusNotifierItem for the tray icon (GNOME needs AppIndicator). File picking uses the desktop portal, `zenity`, or `kdialog`. Where global shortcuts aren't allowed, bind `sona --search`, `sona --agent`, `sona --send-agent`, or `sona --clipboard`.
- **Windows:** Launch at login is available in the packaged/portable builds, not dev runs.
- **macOS:** `mediaremote-adapter` relies on private APIs; source runs without the app bundle fall back to AppleScript (Spotify & Apple Music).

## Build from source

Requires [Blood](https://github.com/anomalyco/blood) `0.0.28` (`workspace.blood`). On Linux, also run `packaging/linux/install-deps.sh` for Clang 19+, `wgpu-native` v29, and XCB/Wayland/FreeType/HarfBuzz/Fontconfig headers.

```sh
curl -fsSL https://raw.githubusercontent.com/anomalyco/blood/HEAD/tools/install/install.sh -o install.sh
sh install.sh --version 0.0.28
export PATH="$HOME/.blood/bin:$PATH"

blood pkg fetch
blood run island.main
```

On macOS, build `mediaremote-adapter` first to control players beyond Spotify and Apple Music:

```sh
bash packaging/macos/build-adapter.sh dist/adapter
blood run island.main
```

## Run tests

```sh
blood check
blood test
blood lint
bash packaging/macos/selftest.sh     # macOS drag-and-drop checks
bash packaging/ci/helpers-test.sh    # media helper script checks
```

End-to-end feature tests ([`packaging/features`](packaging/features)):

```sh
# Linux
bash packaging/linux/feature-test.sh dist/packages/*.deb shots

# Windows (throwaway machine, 100% scaling)
.\packaging\windows\feature-test.ps1 -Setup (Get-Item dist\packages\*-setup.exe).FullName -Shots shots
```

## Files written

| Data | Linux | Windows | macOS |
|---|---|---|---|
| Settings | `~/.config/sona/settings.json` | `%APPDATA%\sona\settings.json` | `~/Library/Application Support/sona/settings.json` |
| Cover cache | `~/.cache/sona/` | `%LOCALAPPDATA%\sona\` | `~/Library/Caches/sona/` |
| Shelf, clipboard, chats, drops | Beside `settings.json` (`shelf.json`, `clipboard.json`, `clips/`, `agent_history.json`, `drops/`) | same | same |
| Launch at login | `~/.config/autostart/io.github.fankrits.sona.desktop` | `HKCU\...\Run` (`SONA`) | macOS login items |

## Releasing

```sh
bash packaging/ci/release.sh 0.5.1
```

Updates `app/package.blood` and `app/version.blood`, commits, tags `v0.5.1`, and pushes. CircleCI builds, tests, and publishes all platforms (see [`.circleci/config.yml`](.circleci/config.yml)).

## Contributing

Contributions, issues, and feature requests are welcome—see the [issues page](https://github.com/Fankrits/SONA/issues).

## Author

**Fankrits** — [@Fankrits](https://github.com/Fankrits)

## License

Copyright © 2026 [Fankrits](https://github.com/Fankrits). Licensed under [GPL-3.0+](LICENSE). Third-party notices are in [THIRD_PARTY.md](THIRD_PARTY.md).
