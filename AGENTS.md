# SONA

A notch / pill island for the desktop, written in Blood with its native `ui` library. macOS is the
main target; Linux and Windows build from the same code. See [README.md](README.md) for features,
platform notes, the file layout and releasing.

## Blood

Do not write Blood from memory. Read `.claude/skills/blood/SKILL.md`, and use `blood guide` and
`blood guide std`, which match the installed toolchain (the copied skill is older, from 0.0.25).

The toolchain version is pinned in `workspace.blood`. `blood` is in `~/.blood/bin`, which may not be
on `PATH` in a non-interactive shell.

## Commands

Run from the repository root.

```sh
blood pkg fetch
blood check
blood test
blood lint
blood run --dev island.main        # the entry is required at the root
bash packaging/ci/helpers-test.sh  # after changing media/
bash packaging/macos/selftest.sh   # after changing app/native/ (macOS)
python3 packaging/features/run.py PROGRAM   # every feature, driving PROGRAM (Linux)
# on Windows: packaging\windows\feature-test.ps1 -Setup SETUP.exe -Shots DIR  (throwaway machine)
```

Linux builds need Clang 19 or later (set `BLOOD_CC`); `packaging/linux/install-deps.sh` sets one up
on Ubuntu.

A dev run on macOS controls any player only after
`bash packaging/macos/build-adapter.sh dist/adapter`; without it, only Spotify and Apple Music.
The login item and the updater work only in the packaged `.app`.

## Structure

| Folder | Holds | Rule |
|---|---|---|
| `core/` | pure logic | No UI or OS access (`caps: []`), so it is all testable headless |
| `media/` | now-playing helpers | Scripts embedded as raw strings, run as a child process |
| `app/` | window, state, views, native code | `model.blood` is state and update, `view/` only draws, `native/` has one layer per system |
| `packaging/` | release packages, CI scripts and the feature test (`features/`) | |

## Things that break if missed

- A feature that is switched off runs no process, listens for nothing and holds no data or pictures.
  A new one starts its helpers from `app/features.blood`, loads its files from `app/stores.blood`,
  loads its pictures in `Assets.follow`, adds a wake in `app/schedule.blood` only for what is on
  screen or running, and subscribes to system events only while it is on. One that holds memory is
  listed in `app/trim.blood`, so that the memory goes back to the system when it is switched.
- On Linux the island's window is closed while nobody uses it (`app/rest.blood`), and a stand-in
  shows a copy of it. Whatever shows on the closed island is part of its `Face` (`app/closed.blood`):
  a change of the face brings the window back, unless it is only a countdown's figure (`Face.still`).
  What moves or changes on its own is drawn on the stand-in by `app/standin.blood` (the equalizer's
  bars, the agent mark, the figure), or else counts in `State.is_quiet`. A change to how a blank
  island is drawn also goes in `app/native/linux/standin.c`, one to the bars in `equalizer_frame`
  (`core/visual.blood`), and one to how the figure is written in `app/native/linux/figures.c`, which
  writes it as the toolkit does. A window that comes back is new: it has no
  pictures yet, and has heard nothing of the pointer.
- In a Wayland session (XWayland) the island's window and the stand-in are both managed windows, and
  the compositor places and stacks them by their properties: one added to the island's window for
  that also goes in `TOLD` (`app/native/linux/window.c`), which the stand-in is given.
- The island can rest while Settings is open, so what Settings can change for the whole app (the
  global shortcuts, which drags are watched) is applied in `app/main.blood` outside the island
  window's block, which only runs while that window exists.
- On Linux the media helper runs only while a media player is on the session bus
  (`app/native/linux/players.c`). The feature test puts a stand-in there when it gives `player.json`.
- An icon that `Art.draws` (`app/assets.blood`) gives to one feature is blank while that feature is
  off: take it out of that list before drawing it anywhere else.
- Each `sona_*` function declared in `app/native/sona.h` needs an implementation on every system,
  or that system fails to link: macOS in `desktop_mac.m`, `pin_mac.m` or `shim_mac.c`, Linux in
  `linux/` and Windows in `windows/` (what both share is in `common/`).
- The feature test clicks views by position: a layout change updates
  `packaging/features/harness/ui.py`, and a new feature gets a check in `packaging/features/scenarios/`.
- The feature test picks tray entries by their place under Wine: a change to
  `app/native/common/menu.c` updates `MENU_ENTRIES` in `packaging/features/harness/windows.py`.
- A new source file under `app/native/` is listed in `app/package.blood` for its system.
- A new framework in `app/package.blood` also goes in `packaging/macos/selftest.sh`.
- `media/macos.blood` must run on bash 3.2. `helpers-test.sh` finds each script by its
  `pub const NAME_SCRIPT: str = r#"` line.
- `app/icons.blood` is generated by `tools/gen_icons.py`: change the script, not the output.
- `app/logo.blood` is generated by `tools/render_icon.py` from the icon SVG: run it after changing that.
- App icons come from `packaging/icon/sona.svg` through `tools/render_icon.py`.
- A version change goes in both `app/package.blood` and `app/version.blood`.
- The package and namespace are still called `island`. That is intended; the product is SONA.

## Security

- Text from an agent, a file name or a player is untrusted. Only `http(s)` addresses an agent names
  are opened; a file is revealed in Finder, never opened or run.
- Clipboard text marked concealed (passwords) is not read.
- The update feed and archives must stay signed. Never commit `key.txt` or any private key.

## Releasing

A pushed tag `v<version>` publishes a release through CircleCI. Do not push a tag unless asked.
