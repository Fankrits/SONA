#!/usr/bin/env bash
# Installs the .deb the way a user would and tries every feature on a virtual desktop
# (packaging/features). CI runs it in a clean Ubuntu 24.04 container.
#   packaging/linux/feature-test.sh PACKAGE.deb SHOTS_DIR
set -euo pipefail

usage="usage: feature-test.sh PACKAGE.deb SHOTS_DIR"
package=$(realpath "${1:?$usage}")
shots=$(realpath -m "${2:?$usage}")
root=$(cd "$(dirname "$0")/../.." && pwd)
as_root() { if [ "$(id -u)" = 0 ]; then "$@"; else sudo "$@"; fi; }

export DEBIAN_FRONTEND=noninteractive
as_root apt-get update -q
as_root apt-get install -y -q --no-install-recommends "$package" \
    dbus-daemon faketime fonts-dejavu-core gir1.2-gtk-3.0 libglib2.0-bin mesa-vulkan-drivers \
    openbox python3 python3-gi python3-xlib xclip xcompmgr xdotool xvfb

python3 "$root/packaging/features/run.py" /usr/bin/sona --shots "$shots"
