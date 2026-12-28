#!/usr/bin/env bash
# Installs the app from the disk image and runs it beside a stand-in music player. Checks that it
# reads the song, and that the closed island hangs centred from the top of the screen. It also
# tries opening it with the pointer. SHOTS gets pictures of the screen. Meant for a throwaway machine such as
# a CI runner.
#   packaging/macos/smoke-test.sh IMAGE.dmg SHOTS
set -euo pipefail

usage="usage: smoke-test.sh IMAGE.dmg SHOTS"
image=${1:?$usage}
shots=${2:?$usage}
here=$(cd "$(dirname "$0")" && pwd)
app="/Applications/Blood Island.app"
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
cp -R "$mount/Blood Island.app" /Applications/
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
open "$player" --args "$here/../icon/blood-island.png"
sleep 3

now_playing=$(/usr/bin/perl "$app/Contents/Resources/mediaremote-adapter.pl" \
    "$app/Contents/Frameworks/MediaRemoteAdapter.framework" get --no-artwork)
[[ $now_playing == *'"Midnight City"'* ]] || fail "The adapter does not see the song: $now_playing"

open --stdout "$log" --stderr "$log" "$app"
sleep 10
pid=$(pgrep -x blood-island) || fail "Blood Island is not running"
# The app keeps a copy of the cover once its helper has read the song.
ls "$HOME"/Library/Caches/blood-island/art-* >/dev/null || fail "The app has not read the cover"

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

screen=$(swift "$here/list-windows.swift" "$pid" | awk '$1 == "screen" { print $2 }')
middle=$(awk -v width="$screen" 'BEGIN { print width / 2 }')
expect_window 212 closed
swift "$here/move-pointer.swift" "$middle" 16
sleep 3
# A warning only: on CircleCI's Mac the moved pointer does not open the island, though it does on a
# real one. The subshell keeps a failure from ending the test.
(expect_window 516 open) || echo "warning: hover did not open the island" >&2
swift "$here/move-pointer.swift" "$middle" 600
sleep 3
expect_window 212 closed-again

pkill -x blood-island
pkill -x fake-player
echo "Blood Island shows the song and stays centred"
