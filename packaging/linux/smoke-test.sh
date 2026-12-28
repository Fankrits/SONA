#!/usr/bin/env bash
# Installs a package the way a user would and starts the app on a virtual display. It must still
# be running after a few seconds, with the island at the top centre showing the clock.
#   packaging/linux/smoke-test.sh PACKAGE SHOT.png    (.deb, .rpm, .pkg.tar.zst or .AppImage)
# CI runs it in clean containers. Ubuntu 22.04's software renderer cannot draw into the
# island's transparent window, so the .deb and the AppImage are tried on 24.04.
set -euo pipefail

usage="usage: smoke-test.sh PACKAGE SHOT.png"
package=$(realpath "${1:?$usage}")
shot=$(realpath -m "${2:?$usage}")
as_root() { if [ "$(id -u)" = 0 ]; then "$@"; else sudo "$@"; fi; }
apt_install() {
    export DEBIAN_FRONTEND=noninteractive
    as_root apt-get update -q
    as_root apt-get install -y -q --no-install-recommends \
        imagemagick mesa-vulkan-drivers x11-xserver-utils xvfb "$@"
}

run=(blood-island)
case $package in
    *.deb) apt_install "$package" ;;
    *.rpm)
        as_root dnf install -y -q "$package" \
            ImageMagick dejavu-sans-fonts mesa-vulkan-drivers xorg-x11-server-Xvfb xsetroot
        ;;
    *.pkg.tar.zst)
        as_root pacman -Syu --noconfirm --quiet \
            imagemagick ttf-dejavu vulkan-swrast xorg-server-xvfb xorg-xsetroot
        as_root pacman -U --noconfirm "$package"
        ;;
    *.AppImage)
        # An AppImage brings only the app; these libraries are on any desktop already.
        apt_install libfontconfig1 libfreetype6 libharfbuzz0b libvulkan1 libwayland-client0 \
            libxcb-randr0 libxcb1 libxkbcommon0
        run=("$package" --appimage-extract-and-run)
        ;;
    *) echo "unknown package: $package" >&2 && exit 1 ;;
esac

log=$(mktemp)
# -noreset keeps the background colour after xsetroot, the only client then, disconnects.
Xvfb :99 -screen 0 1280x720x24 -noreset >/dev/null 2>&1 &
xvfb=$!
app=
trap 'kill $app $xvfb 2>/dev/null || true' EXIT
export DISPLAY=:99
for _ in $(seq 50); do xsetroot -solid '#2f4f6f' 2>/dev/null && break; sleep 0.1; done

"${run[@]}" >"$log" 2>&1 &
app=$!
sleep 8
if ! kill -0 "$app" 2>/dev/null; then
    cat "$log"
    echo "Blood Island exited" >&2
    exit 1
fi
import -window root "$shot"
# The island is black at the top centre, its clock text bright; beside it the background shows.
top=$(convert "$shot" -format '%[hex:p{640,1}]' info:)
side=$(convert "$shot" -format '%[hex:p{100,1}]' info:)
text=$(convert "$shot" -crop 212x32+534+0 +repage -format '%[fx:maxima > 0.8]' info:)
if [[ $top != 000000* || $side != 2F4F6F* || $text != 1 ]]; then
    cat "$log"
    echo "the island is missing or empty (centre $top, side $side, text $text)" >&2
    exit 1
fi
echo "Blood Island is running, showing the clock at the top centre"
