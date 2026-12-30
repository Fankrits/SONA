#!/usr/bin/env bash
# Collects the licence notices that ship inside every package into DIR.
#   packaging/ci/notices.sh DIR     (BLOOD_HOME: the unpacked Blood toolchain)
set -euo pipefail

dir=${1:?usage: notices.sh DIR}
root=$(cd "$(dirname "$0")/../.." && pwd)
blood=${BLOOD_HOME:?set BLOOD_HOME to the Blood toolchain directory}
mkdir -p "$dir"
cp "$root/LICENSE" "$dir/SONA-LICENSE.txt"
cp "$root/THIRD_PARTY.md" "$dir/THIRD_PARTY.md"
cp "$blood/LICENSE" "$dir/BLOOD-LICENSE.txt"
cp "$blood/THIRD-PARTY-NOTICES.md" "$dir/BLOOD-THIRD-PARTY-NOTICES.md"
cp "$blood/UNICODE-LICENSE.txt" "$dir/UNICODE-LICENSE.txt"
