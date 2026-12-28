#!/usr/bin/env bash
# Installs the app from the disk image, opens it, and checks it is still running after a few
# seconds. SHOT.png gets the screen. Meant for a throwaway machine such as a CI runner.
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
if ! pgrep -x blood-island >/dev/null; then
    cat "$log"
    echo "Blood Island is not running" >&2
    exit 1
fi
screencapture -x "$shot"
pkill -x blood-island
echo "Blood Island is running"
