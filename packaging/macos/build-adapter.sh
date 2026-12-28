#!/usr/bin/env bash
# Builds mediaremote-adapter, at a pinned commit, into DIR: the framework and its Perl script.
#   packaging/macos/build-adapter.sh DIR
set -euo pipefail

dir=${1:?usage: build-adapter.sh DIR}
commit=ca788dc4375c50433e64c7891a8002eda2018a3d # v0.9.1
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT

command -v cmake >/dev/null || brew install cmake
git init -q "$work/src"
git -C "$work/src" fetch -q --depth 1 https://github.com/ungive/mediaremote-adapter.git "$commit"
git -C "$work/src" checkout -q FETCH_HEAD
cmake -S "$work/src" -B "$work/build" -DCMAKE_BUILD_TYPE=Release
cmake --build "$work/build" --target MediaRemoteAdapter

mkdir -p "$dir"
rm -rf "$dir/MediaRemoteAdapter.framework"
cp -R "$work/build/MediaRemoteAdapter.framework" "$dir/"
cp "$work/src/bin/mediaremote-adapter.pl" "$dir/"
