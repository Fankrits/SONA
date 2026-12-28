#!/usr/bin/env bash
# Unpacks the Blood toolchain that workspace.blood pins into DIR, after checking it against the
# release's SHA256SUMS.txt. Runs on Linux, macOS and Windows (Git Bash). On CircleCI it also
# puts blood on PATH and sets BLOOD_HOME for the steps that follow.
#   packaging/ci/get-blood.sh DIR
set -euo pipefail

dir=${1:?usage: get-blood.sh DIR}
root=$(cd "$(dirname "$0")/../.." && pwd)
version=$(sed -n 's/^ *toolchain: *"\([^"]*\)".*/\1/p' "$root/workspace.blood")

case $(uname -s)-$(uname -m) in
    Linux-x86_64) asset=blood-$version-linux-x86_64.tar.gz ;;
    Darwin-arm64) asset=blood-$version-macos-arm64.tar.gz ;;
    MINGW*-x86_64 | MSYS*-x86_64) asset=blood-$version-windows-x86_64.zip ;;
    *) echo "no Blood release for $(uname -sm)" >&2 && exit 1 ;;
esac

base=https://github.com/anomalyco/blood/releases/download/v$version
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
curl -fsSL --retry 3 -o "$tmp/$asset" "$base/$asset"
curl -fsSL --retry 3 -o "$tmp/SHA256SUMS.txt" "$base/SHA256SUMS.txt"
grep " $asset\$" "$tmp/SHA256SUMS.txt" >"$tmp/asset.sha256"
if command -v sha256sum >/dev/null; then
    (cd "$tmp" && sha256sum -c asset.sha256)
else
    (cd "$tmp" && shasum -a 256 -c asset.sha256)
fi

mkdir -p "$dir"
dir=$(cd "$dir" && pwd)
case $asset in
    *.zip) unzip -q -o "$tmp/$asset" -d "$dir" ;;
    *) tar -xzf "$tmp/$asset" -C "$dir" ;;
esac

# The Windows archive keeps its programs in bin/.
bin=$dir
if [ -d "$dir/bin" ]; then bin=$dir/bin; fi
if [ -n "${BASH_ENV:-}" ]; then
    # $PATH stays literal here, to be expanded when a later step reads the file.
    # shellcheck disable=SC2016
    printf 'export PATH="%s:$PATH"\nexport BLOOD_HOME="%s"\n' "$bin" "$dir" >>"$BASH_ENV"
fi
echo "Blood $version unpacked into $dir"
