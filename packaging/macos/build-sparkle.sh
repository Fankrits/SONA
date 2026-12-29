#!/usr/bin/env bash
# Unpacks Sparkle (MIT), at a pinned version and checksum, into DIR: Sparkle.framework, its tools
# in bin/ and its LICENSE.
#   packaging/macos/build-sparkle.sh DIR
set -euo pipefail

dir=${1:?usage: build-sparkle.sh DIR}
version=2.11.1
sha256=d1ab0b72bb04127d1bc3c530a65521a69399149c772d18937e4b5a18a73ade98
work=$(mktemp -d)
trap 'rm -rf "${work:?}"' EXIT

curl -fsSL -o "$work/sparkle.tar.xz" \
    "https://github.com/sparkle-project/Sparkle/releases/download/$version/Sparkle-$version.tar.xz"
echo "$sha256  $work/sparkle.tar.xz" | shasum -a 256 -c - >/dev/null
mkdir -p "$dir"
rm -rf "${dir:?}/Sparkle.framework" "${dir:?}/bin" "${dir:?}/LICENSE"
tar -xJf "$work/sparkle.tar.xz" -C "$dir" ./Sparkle.framework ./bin ./LICENSE
