#!/usr/bin/env bash
# What building on Ubuntu 22.04 needs. 22.04 is the oldest release the packages support, so they
# run on anything with glibc 2.35 or newer. Installs a recent clang (unless BLOOD_CC is set),
# the C libraries Blood's UI links, and wgpu-native.
set -euo pipefail

llvm=23
wgpu=29.0.1.1
wgpu_sha256=95a4d90c071005a98d03eab348beaa6b07e16eb00d1dcdb9f8348f75eb97ec5a

as_root() { if [ "$(id -u)" = 0 ]; then "$@"; else sudo "$@"; fi; }
export DEBIAN_FRONTEND=noninteractive

as_root apt-get update -q
as_root apt-get install -y -q --no-install-recommends \
    binutils ca-certificates curl file gcc git libc6-dev libfontconfig1-dev libfreetype-dev \
    libharfbuzz-dev libwayland-dev libxcb-randr0-dev libxcb-shape0-dev libxcb-xfixes0-dev \
    libxcb1-dev libxkbcommon-dev \
    librsvg2-bin patchelf unzip xz-utils

# Jammy's newest clang is 15, but Blood's UI is C23 and uses #embed, which needs clang 19 or later.
if [ -z "${BLOOD_CC:-}" ]; then
    as_root mkdir -p /etc/apt/keyrings
    curl -fsSL https://apt.llvm.org/llvm-snapshot.gpg.key | as_root tee /etc/apt/keyrings/llvm.asc >/dev/null
    echo "deb [signed-by=/etc/apt/keyrings/llvm.asc] https://apt.llvm.org/jammy/ llvm-toolchain-jammy-$llvm main" |
        as_root tee /etc/apt/sources.list.d/llvm.list >/dev/null
    as_root apt-get update -q
    as_root apt-get install -y -q --no-install-recommends "clang-$llvm" "lld-$llvm"
    if [ -n "${BASH_ENV:-}" ]; then echo "export BLOOD_CC=clang-$llvm" >>"$BASH_ENV"; fi
fi

# Only wgpu-native's static library is installed, so the program carries it and needs no
# package of its own for it.
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
curl -fsSL --retry 3 -o "$tmp/wgpu.zip" \
    "https://github.com/gfx-rs/wgpu-native/releases/download/v$wgpu/wgpu-linux-x86_64-release.zip"
echo "$wgpu_sha256  $tmp/wgpu.zip" | sha256sum -c --quiet -
unzip -q "$tmp/wgpu.zip" -d "$tmp/wgpu"
as_root install -D -m 644 -t /usr/local/include/webgpu "$tmp"/wgpu/include/webgpu/*.h
as_root rm -f /usr/local/lib/libwgpu_native.so
as_root install -m 644 "$tmp/wgpu/lib/libwgpu_native.a" /usr/local/lib/libwgpu_native.a
