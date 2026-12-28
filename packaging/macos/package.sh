#!/usr/bin/env bash
# Puts the built macOS program into "Blood Island.app" on a disk image.
#   packaging/macos/package.sh BINARY VERSION NOTICES OUTDIR
# NOTICES is the directory packaging/ci/notices.sh wrote.
set -euo pipefail
umask 022 # installed files must not be group or world writable

usage="usage: package.sh BINARY VERSION NOTICES OUTDIR"
binary=${1:?$usage}
version=${2:?$usage}
notices=$(cd "${3:?$usage}" && pwd)
out=$(mkdir -p "${4:?$usage}" && cd "$4" && pwd)
here=$(cd "$(dirname "$0")" && pwd)
root=$(cd "$here/../.." && pwd)
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT

app="$work/image/Blood Island.app"
mkdir -p "$app/Contents/MacOS" "$app/Contents/Resources"
install -m 755 "$binary" "$app/Contents/MacOS/blood-island"
sed "s/@VERSION@/$version/g" "$here/Info.plist" >"$app/Contents/Info.plist"
install -m 644 "$notices"/* "$app/Contents/Resources/"

iconset=$work/AppIcon.iconset
mkdir "$iconset"
resize() { sips -z "$1" "$1" "$root/packaging/icon/blood-island.png" --out "$iconset/$2.png" >/dev/null; }
for size in 16 32 128 256 512; do
    resize "$size" "icon_${size}x$size"
    resize $((size * 2)) "icon_${size}x$size@2x"
done
iconutil -c icns -o "$app/Contents/Resources/AppIcon.icns" "$iconset"

# An ad-hoc signature. Without an Apple Developer ID the app cannot be notarised, so the first
# launch needs "Open Anyway" in System Settings (see the README).
codesign --force --sign - "$app"
codesign --verify --strict "$app"

ln -s /Applications "$work/image/Applications"
image=$out/blood-island-$version-macos-arm64.dmg
# hdiutil now and then reports "Resource busy" on build machines, so try a few times.
for attempt in 1 2 3; do
    if hdiutil create -volname "Blood Island" -srcfolder "$work/image" -ov -format UDZO "$image"; then
        break
    fi
    [ "$attempt" = 3 ] && exit 1
    sleep 10
done
