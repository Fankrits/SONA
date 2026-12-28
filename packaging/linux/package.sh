#!/usr/bin/env bash
# Turns the built Linux program into .deb, .rpm, Arch and AppImage packages.
#   packaging/linux/package.sh BINARY VERSION NOTICES OUTDIR
# NOTICES is the directory packaging/ci/notices.sh wrote. Needs what install-deps.sh installs.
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

# Downloads a pinned build tool and checks it.
fetch() { # URL SHA256 FILE
    curl -fsSL --retry 3 -o "$3" "$1"
    echo "$2  $3" | sha256sum -c --quiet -
}

# One tree of installed files, shared by every format.
tree=$work/tree
install -D -m 755 "$binary" "$tree/usr/bin/blood-island"
patchelf --remove-rpath "$tree/usr/bin/blood-island"
strip "$tree/usr/bin/blood-island"
install -D -m 644 "$here/blood-island.desktop" "$tree/usr/share/applications/blood-island.desktop"
icons=$tree/usr/share/icons/hicolor
install -D -m 644 "$root/packaging/icon/blood-island.svg" "$icons/scalable/apps/blood-island.svg"
mkdir -p "$icons/256x256/apps"
rsvg-convert -w 256 -h 256 "$root/packaging/icon/blood-island.svg" -o "$icons/256x256/apps/blood-island.png"
mkdir -p "$tree/usr/share/doc/blood-island"
install -m 644 "$notices"/* "$tree/usr/share/doc/blood-island/"

fetch https://github.com/goreleaser/nfpm/releases/download/v2.49.2/nfpm_2.49.2_Linux_x86_64.tar.gz \
    494554fc9105c0bcea5c5e8e6cb9b4ac155ff5b22f27501c9e9e8d8803ca1c15 "$work/nfpm.tar.gz"
tar -xzf "$work/nfpm.tar.gz" -C "$work" nfpm
for format in deb rpm archlinux; do
    (cd "$tree" && VERSION=$version "$work/nfpm" package --config "$here/nfpm.yaml" \
        --packager "$format" --target "$out/")
done

appdir=$work/BloodIsland.AppDir
cp -a "$tree" "$appdir"
ln -s usr/bin/blood-island "$appdir/AppRun"
cp "$here/blood-island.desktop" "$root/packaging/icon/blood-island.svg" "$appdir/"
cp "$icons/256x256/apps/blood-island.png" "$appdir/.DirIcon"
fetch https://github.com/AppImage/appimagetool/releases/download/1.9.1/appimagetool-x86_64.AppImage \
    ed4ce84f0d9caff66f50bcca6ff6f35aae54ce8135408b3fa33abfc3cb384eb0 "$work/appimagetool"
fetch https://github.com/AppImage/type2-runtime/releases/download/20251108/runtime-x86_64 \
    2fca8b443c92510f1483a883f60061ad09b46b978b2631c807cd873a47ec260d "$work/runtime"
chmod +x "$work/appimagetool"
# appimagetool is itself an AppImage; extract-and-run lets it work where FUSE is missing.
ARCH=x86_64 "$work/appimagetool" --appimage-extract-and-run --no-appstream \
    --runtime-file "$work/runtime" "$appdir" "$out/blood-island-$version-x86_64.AppImage"

ls -l "$out"
