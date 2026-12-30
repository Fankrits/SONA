#!/usr/bin/env bash
# Builds and runs the self-test of app/native/desktop_mac.m: file drags, the menu bar item's
# entries, thumbnails and more, played by stand-ins. It shows no window.
#   packaging/macos/selftest.sh
set -euo pipefail

root=$(cd "$(dirname "$0")/../.." && pwd)
work=$(mktemp -d)
trap 'rm -rf "${work:?}"' EXIT
clang -fobjc-arc -mmacosx-version-min=15.0 -Wall -Wno-unused-parameter \
    "$root/app/native/desktop_mac.m" "$root/app/native/selftest_mac.m" \
    -framework AppKit -framework ApplicationServices -framework Carbon -framework ImageIO -framework QuartzCore -framework QuickLookThumbnailing \
    -framework ServiceManagement -framework UniformTypeIdentifiers -o "$work/selftest"
"$work/selftest"
