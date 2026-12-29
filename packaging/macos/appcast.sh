#!/usr/bin/env bash
# Writes OUTDIR/appcast.xml, the feed the installed app reads to find updates, for the disk image
# in PACKAGES, signed with SPARKLE_ED_PRIVATE_KEY. Without the key, no feed is written: the
# release still happens, and installed apps are not told about it.
#   packaging/macos/appcast.sh PACKAGES SPARKLE OUTDIR     (SPARKLE: build-sparkle.sh's DIR)
set -euo pipefail

usage="usage: appcast.sh PACKAGES SPARKLE OUTDIR"
packages=$(cd "${1:?$usage}" && pwd)
sparkle=$(cd "${2:?$usage}" && pwd)
out=$(mkdir -p "${3:?$usage}" && cd "$3" && pwd)
root=$(cd "$(dirname "$0")/../.." && pwd)
version=$(bash "$root/packaging/ci/version.sh")

if [ -z "${SPARKLE_ED_PRIVATE_KEY:-}" ]; then
    # An app that carries a public key expects a feed: a release without one would strand it.
    if [ -n "$(plutil -extract SUPublicEDKey raw "$root/packaging/macos/Info.plist")" ]; then
        echo "SPARKLE_ED_PRIVATE_KEY is not set, but Info.plist has SUPublicEDKey" >&2
        exit 1
    fi
    # The file gives CircleCI's workspace something to carry on.
    echo "SPARKLE_ED_PRIVATE_KEY is not set: no update feed" | tee "$out/no-feed" >&2
    exit 0
fi
work=$(mktemp -d)
trap 'rm -rf "${work:?}"' EXIT
cp "$packages"/*-macos-arm64.dmg "$work/"
releases=https://github.com/Fankrits/blood-island/releases
# The key goes in on standard input, so it is never in a file or on the command line.
printf '%s' "$SPARKLE_ED_PRIVATE_KEY" |
    "$sparkle/bin/generate_appcast" --ed-key-file - \
        --download-url-prefix "$releases/download/v$version/" --link "$releases" \
        --maximum-deltas 0 -o "$out/appcast.xml" "$work"
# publish.sh replaces the live feed with this file, so it must be signed.
grep -q 'sparkle:edSignature' "$out/appcast.xml" || { echo "appcast.xml is not signed" >&2; exit 1; }
