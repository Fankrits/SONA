#!/usr/bin/env bash
# Runs the macOS and Linux media helpers against stand-in osascript and playerctl, so choosing a
# media source is checked without any player.
#   packaging/ci/helpers-test.sh
set -euo pipefail

root=$(cd "$(dirname "$0")/../.." && pwd)
work=$(mktemp -d)
pid=
trap '[ -z "$pid" ] || kill "$pid" 2>/dev/null || true; rm -rf "${work:?}"' EXIT
mkdir -p "$work/bin" "$work/home"
export FAKE_LOG=$work/control

# Both players run, and each names itself as the artist.
cat >"$work/bin/osascript" <<'SH'
#!/bin/bash
case "$*" in
    *'is running'*) echo true ;;
    *'" to '*) echo "$*" >>"$FAKE_LOG" ;; # a control command
    *'"Spotify"'*) printf 'playing\037Song\037Spotify\0371000\037200000\037\n' ;;
    *'"Music"'*) printf 'paused\037Song\037Music\0372000\037100000\037\n' ;;
esac
SH
cat >"$work/bin/playerctl" <<'SH'
#!/bin/bash
player=any
case $1 in --player=*) player=${1#--player=}; shift ;; esac
case $1 in
    metadata) printf 'playing\037Song\037%s\0371000000\037200000000\037\n' "$player" ;;
    *) echo "$player $*" >>"$FAKE_LOG" ;;
esac
SH
chmod +x "$work/bin/osascript" "$work/bin/playerctl"

start() { # FILE NAME
    local script
    script=$(sed -n "/^pub const $2_SCRIPT: str = r#\"\$/,/^\"#\$/p" "$root/media/$1.blood" | sed '1d;$d')
    rm -f "$work/in" "$work/out" "$FAKE_LOG"
    mkfifo "$work/in"
    PATH="$work/bin:$PATH" HOME="$work/home" XDG_CACHE_HOME="$work/home" \
        BLOOD_ISLAND_CONTENTS="$work/none" bash -c "$script" <"$work/in" >"$work/out" &
    pid=$!
    exec 3>"$work/in"
}

stop() {
    kill "$pid" 2>/dev/null || true
    wait "$pid" 2>/dev/null || true
    pid=
    exec 3>&-
}

say() { printf '%s\n' "$1" >&3; }

# Waits for TEXT in the newest line of FILE.
expect() { # FILE TEXT
    for _ in $(seq 60); do
        if tail -n 1 "$1" 2>/dev/null | grep -qF -- "$2"; then return 0; fi
        sleep 0.1
    done
    echo "FAIL: expected '$2' in $(basename "$1"), got: $(tail -n 1 "$1" 2>/dev/null)" >&2
    exit 1
}
tab=$(printf '\t')

start macos MACOS
expect "$work/out" "${tab}Spotify${tab}"
say 'source music'
expect "$work/out" "${tab}Music${tab}"
say toggle
expect "$FAKE_LOG" 'application "Music" to playpause'
say 'source spotify'
expect "$work/out" "${tab}Spotify${tab}"
say next
expect "$FAKE_LOG" 'application "Spotify" to next track'
stop

start linux LINUX
expect "$work/out" "${tab}any${tab}"
say 'source spotify'
expect "$work/out" "${tab}spotify${tab}"
say toggle
expect "$FAKE_LOG" 'spotify play-pause'
say 'source music'
expect "$work/out" "${tab}any${tab}"
stop

echo "media helpers passed"
