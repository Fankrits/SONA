Blood Island @VERSION@: a notch or island at the top of the screen with a timer, music controls
and, on macOS, a file shelf and AirDrop.

| Your system | Download |
|---|---|
| Windows 10 or 11 (x64) | `blood-island-@VERSION@-windows-x64-setup.exe`, or the portable `.zip` |
| macOS 15 or later (Apple Silicon) | `blood-island-@VERSION@-macos-arm64.dmg` |
| Debian 12+, Ubuntu 22.04+ | `blood-island_@VERSION@_amd64.deb` |
| Fedora, openSUSE | `blood-island-@VERSION@-1.x86_64.rpm` |
| Arch, Manjaro | `blood-island-@VERSION@-1-x86_64.pkg.tar.zst` |
| Any other Linux | `blood-island-@VERSION@-x86_64.AppImage` |

**Install and first start**

- **Windows:** the installer is not signed, so SmartScreen may warn: choose *More info*, then
  *Run anyway*. It installs for your account only.
- **macOS:** drag the app to Applications. It is not notarised, so the first start is refused;
  then choose *Open Anyway* under *System Settings* > *Privacy & Security*.
- **Linux:** `sudo apt install ./blood-island_@VERSION@_amd64.deb` (or `dnf install`,
  `zypper install` or `pacman -U` for the others). Run the AppImage after `chmod +x`.
  Music control needs `playerctl`.

The Windows and Linux programs need a 64-bit CPU from about 2013 or later (x86-64-v3).
Music control on Windows and macOS has not been tried on a real desktop yet.

Checksums are in `SHA256SUMS.txt`.
