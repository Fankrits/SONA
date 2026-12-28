#!/usr/bin/env bash
# Installs the app from the disk image, opens it, and checks that after a few seconds it is still
# running and shows a window at the top of the screen. SHOT.png gets the screen. Meant for a throwaway machine such as a CI
# runner.
#   packaging/macos/smoke-test.sh IMAGE.dmg SHOT.png
set -euo pipefail

image=${1:?usage: smoke-test.sh IMAGE.dmg SHOT.png}
shot=${2:?usage: smoke-test.sh IMAGE.dmg SHOT.png}
mount=$(mktemp -d)
hdiutil attach "$image" -mountpoint "$mount" -nobrowse -quiet
cp -R "$mount/Blood Island.app" /Applications/
hdiutil detach "$mount" -quiet

log=$(mktemp)
open --stdout "$log" --stderr "$log" "/Applications/Blood Island.app"
sleep 10
if ! pid=$(pgrep -x blood-island); then
    cat "$log"
    echo "Blood Island is not running" >&2
    exit 1
fi
windows=$(swift "$(dirname "$0")/list-windows.swift" "$pid")
# The second column is the distance from the top of the screen.
if ! awk '$2 == 0 { found = 1 } END { exit !found }' <<<"$windows"; then
    cat "$log"
    echo "Blood Island has no window at the top of the screen: ${windows:-none}" >&2
    exit 1
fi
screencapture -x "$shot" || echo "could not capture the screen" >&2
pkill -x blood-island
echo "Blood Island is running, with windows (x y width height):"
echo "$windows"
