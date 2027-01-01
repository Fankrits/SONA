#!/usr/bin/env bash
# Installs the app from the disk image and runs it beside a stand-in music player. Checks that it
# reads the song, and that the island's window hangs centred from the top of the screen. On macOS
# the window keeps its open size while the island is closed. SHOTS gets pictures of the screen.
# Meant for a throwaway machine such as a CI runner.
#   packaging/macos/smoke-test.sh IMAGE.dmg SHOTS
set -euo pipefail

usage="usage: smoke-test.sh IMAGE.dmg SHOTS"
image=${1:?$usage}
shots=${2:?$usage}
here=$(cd "$(dirname "$0")" && pwd)
app="/Applications/SONA.app"
work=$(mktemp -d)
log=$work/app.log
mkdir -p "$shots"

fail() {
    cat "$log" 2>/dev/null || true
    echo "$1" >&2
    exit 1
}

mount=$(mktemp -d)
hdiutil attach "$image" -mountpoint "$mount" -nobrowse -quiet
cp -R "$mount/SONA.app" /Applications/
hdiutil detach "$mount" -quiet

# The player needs a bundle identifier to count as one, so it gets a bundle of its own.
player="$work/Fake Player.app"
mkdir -p "$player/Contents/MacOS"
swiftc -o "$player/Contents/MacOS/fake-player" "$here/fake-player.swift"
plutil -create xml1 "$player/Contents/Info.plist"
plutil -insert CFBundleIdentifier -string io.github.fankrits.fake-player "$player/Contents/Info.plist"
plutil -insert CFBundleExecutable -string fake-player "$player/Contents/Info.plist"
plutil -insert CFBundlePackageType -string APPL "$player/Contents/Info.plist"
codesign --force --sign - "$player"
open "$player" --args "$here/../icon/sona.png"
sleep 3

now_playing=$(/usr/bin/perl "$app/Contents/Resources/mediaremote-adapter.pl" \
    "$app/Contents/Frameworks/MediaRemoteAdapter.framework" get --no-artwork)
[[ $now_playing == *'"Midnight City"'* ]] || fail "The adapter does not see the song: $now_playing"

open --stdout "$log" --stderr "$log" "$app"
sleep 10
pid=$(pgrep -x sona) || fail "SONA is not running"
# The app keeps a copy of the cover once its helper has read the song.
ls "$HOME"/Library/Caches/sona/art-* >/dev/null || fail "The app has not read the cover"

# Fails unless the app has a window of the given width, centred at the top of the screen.
expect_window() {
    local windows
    windows=$(swift "$here/list-windows.swift" "$pid")
    echo "$2: $windows" | tr '\n' ' '
    echo
    screencapture -x "$shots/macos-$2.png" || echo "could not capture the screen" >&2
    awk -v width="$1" '
        $1 == "screen" { screen = $2 }
        $1 != "screen" && $2 == 0 && $3 == width && ($1 + $3 / 2 - screen / 2) ^ 2 <= 1 { found = 1 }
        END { exit !found }' <<<"$windows" || fail "No centred window $1 points wide while $2"
}

expect_window 516 closed

# What the app costs while idle: its footprint, Activity Monitor's "Memory", broken down by kind
# of memory (window buffers are IOSurface, Metal's are IOAccelerator), and its helpers'.
sudo -n vmmap --summary "$pid" 2>/dev/null || echo "could not read the app's memory footprint"
ps -ax -o pid=,ppid=,rss=,comm= | awk -v app="$pid" \
    '$2 == app || child[$2] { child[$1] = 1; print "helper: " $3 " kB " $4 }'

pkill -x sona
pkill -x fake-player
echo "SONA shows the song and stays centred"
