#!/usr/bin/env bash
# Installs wgpu-native, the graphics library a Linux build of SONA carries, in /usr/local. It is
# built from source for one setting: the official build reserves GPU memory in blocks of 128 MiB
# and 64 MiB however small the window, and smaller blocks leave SONA about 4 MB lighter.
#   packaging/linux/build-wgpu.sh
# The build is kept in ~/.cache/sona-wgpu, so it is made once for each version of this script.
# Rust is installed first if rustup is missing.
set -euo pipefail

version=29.0.1.1
commit=6aed50955d934ac36049ba8d002034841633ae02 # tagged v$version
release_sha256=95a4d90c071005a98d03eab348beaa6b07e16eb00d1dcdb9f8348f75eb97ec5a
toolchain=1.93 # what its rust-toolchain.toml asks for
rustup=1.29.4
rustup_sha256=dd881cd289f588cae10e098b675fe77e2dc66cba7246a2ef2381f33a0f363c13

as_root() { if [ "$(id -u)" = 0 ]; then "$@"; else sudo "$@"; fi; }
cache=${XDG_CACHE_HOME:-$HOME/.cache}/sona-wgpu
built=$cache/$(sha256sum "$0" | cut -c 1-16)
# Filled beside its place and renamed into it, so an interrupted run leaves nothing to trust.
part=$built.part
tmp=$(mktemp -d)
trap 'rm -rf "$tmp" "$part"' EXIT

if [ ! -d "$built" ]; then
    # The release has the headers, one of which the source keeps in a submodule.
    curl -fsSL --retry 3 -o "$tmp/release.zip" \
        "https://github.com/gfx-rs/wgpu-native/releases/download/v$version/wgpu-linux-x86_64-release.zip"
    echo "$release_sha256  $tmp/release.zip" | sha256sum -c --quiet -
    rm -rf "$part"
    mkdir -p "$part"
    unzip -q "$tmp/release.zip" 'include/*' -d "$part"

    git init -q "$tmp/source"
    git -C "$tmp/source" fetch -q --depth 1 https://github.com/gfx-rs/wgpu-native "$commit"
    git -C "$tmp/source" checkout -q FETCH_HEAD
    cp "$part/include/webgpu/webgpu.h" "$tmp/source/ffi/webgpu-headers/"

    # Smaller first blocks, as the README of Blood's UI toolkit advises. The second line fails the
    # build if a new version has moved the setting.
    sed -i 's/memory_hints: Default::default(),/memory_hints: wgt::MemoryHints::MemoryUsage,/' "$tmp/source/src/conv.rs"
    grep -qF 'memory_hints: wgt::MemoryHints::MemoryUsage,' "$tmp/source/src/conv.rs"

    export PATH=$PATH:${CARGO_HOME:-$HOME/.cargo}/bin
    if ! command -v rustup >/dev/null; then
        curl -fsSL --retry 3 -o "$tmp/rustup-init" \
            "https://static.rust-lang.org/rustup/archive/$rustup/x86_64-unknown-linux-gnu/rustup-init"
        echo "$rustup_sha256  $tmp/rustup-init" | sha256sum -c --quiet -
        chmod +x "$tmp/rustup-init"
        "$tmp/rustup-init" -y -q --no-modify-path --default-toolchain none
    fi
    rustup toolchain install "$toolchain" --profile minimal
    (cd "$tmp/source" && rustup run "$toolchain" cargo build --release --locked)

    cp "$tmp/source/target/release/libwgpu_native.a" "$part/"
    mv "$part" "$built"
fi

# Only the static library is installed, so the program carries it and needs no package of its own
# for it.
as_root install -D -m 644 -t /usr/local/include/webgpu "$built"/include/webgpu/*.h
as_root rm -f /usr/local/lib/libwgpu_native.so
as_root install -m 644 "$built/libwgpu_native.a" /usr/local/lib/libwgpu_native.a
