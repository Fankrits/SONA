#!/usr/bin/env bash
# Runs the macOS and Linux media helpers against stand-in osascript, playerctl and
# mediaremote-adapter, so choosing a media source and following changes are checked without any
# player.
#   packaging/ci/helpers-test.sh
set -euo pipefail

root=$(cd "$(dirname "$0")/../.." && pwd)
work=$(mktemp -d)
pid=
trap '[ -z "$pid" ] || kill "$pid" 2>/dev/null || true; rm -rf "${work:?}"' EXIT
mkdir -p "$work/bin" "$work/home" "$work/adapter/Resources" \
    "$work/adapter/Frameworks/MediaRemoteAdapter.framework"
export FAKE_LOG=$work/control FAKE_PLAYING=$work/playing FAKE_TRACK=$work/track FAKE_POSITION=$work/position FAKE_ASKED=$work/asked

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
# A player names itself as the artist. Its status and title are in FAKE_TRACK, if there is one,
# and it tells of a change to that file the way `--follow` does. It seeks a moment after it is
# asked to, and tells nothing of that.
cat >"$work/bin/playerctl" <<'SH'
#!/bin/bash
player=any
case $1 in --player=*) player=${1#--player=}; shift ;; esac
case $1 in
    metadata)
        echo >>"$FAKE_ASKED"
        status=playing title=Song
        [ -f "$FAKE_TRACK" ] && { status=$(head -n 1 "$FAKE_TRACK"); title=$(tail -n +2 "$FAKE_TRACK"); }
        position=$(cat "$FAKE_POSITION" 2>/dev/null || echo 1000000)
        printf '%s\037%s\037%s\037%s\037200000000\037\n' "$status" "$title" "$player" "$position" ;;
    position)
        echo "$player $*" >>"$FAKE_LOG"
        (sleep 0.5 && echo "${2%.*}000000" >"$FAKE_POSITION") >/dev/null 2>&1 & ;;
    --all-players)
        told=
        while true; do
            now=$(cat "$FAKE_TRACK" 2>/dev/null)
            [ "$now" = "$told" ] || { told=$now; printf '%s\n' "$now"; }
            sleep 0.1
        done ;;
    *) echo "$player $*" >>"$FAKE_LOG" ;;
esac
SH
printf '#!/bin/bash\n' >"$work/bin/pgrep" # both players run
chmod +x "$work/bin/osascript" "$work/bin/playerctl" "$work/bin/pgrep"

# What plays is the JSON in FAKE_PLAYING, and nothing while it is empty.
cat >"$work/adapter/Resources/mediaremote-adapter.pl" <<'PL'
use strict;
use warnings;
$| = 1;
my (undef, $command, @options) = @ARGV;

sub playing {
    open my $file, '<', $ENV{FAKE_PLAYING} or return 'null';
    my $line = <$file> // '';
    chomp $line;
    return $line eq '' ? 'null' : $line;
}

if ($command eq 'get') {
    print playing(), "\n";
} elsif ($command eq 'stream') {
    my $last = '';
    while (1) {
        my $now = playing();
        if ($now ne $last) {
            $last = $now;
            my $payload = $now eq 'null' ? '{}' : $now;
            print qq({"type":"data","diff":false,"payload":$payload}\n);
        }
        select undef, undef, undef, 0.1;
    }
} else {
    open my $log, '>>', $ENV{FAKE_LOG} or die;
    print $log "$command @options\n";
}
PL

# A song with a picture, so that no cover is looked for online.
song() { # TITLE
    printf '{"playing":true,"title":"%s","artist":"Adapter","elapsedTime":1,"duration":200,' "$1"
    printf '"bundleIdentifier":"io.test","artworkMimeType":"image/png","artworkData":"%s"}' \
        iVBORw0KGgoAAAANSUhEUgAAAAEAAAABCAYAAAAfFcSJAAAADUlEQVR42mNk+M9QDwADhgGAWjR9awAAAABJRU5ErkJggg==
}
play() { printf '%s\n' "$1" >"$FAKE_PLAYING.new" && mv "$FAKE_PLAYING.new" "$FAKE_PLAYING"; }

start() { # FILE NAME [APP CONTENTS]
    local script
    script=$(sed -n "/^pub const $2_SCRIPT: str = r#\"\$/,/^\"#\$/p" "$root/media/$1.blood" | sed '1d;$d')
    rm -f "$work/in" "$work/out" "$FAKE_LOG"
    mkfifo "$work/in"
    PATH="$work/bin:$PATH" HOME="$work/home" XDG_CACHE_HOME="$work/home" \
        SONA_CONTENTS="${3:-$work/none}" bash -c "$script" <"$work/in" >"$work/out" &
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
track() { printf '%s\n' "$@" >"$FAKE_TRACK.new" && mv "$FAKE_TRACK.new" "$FAKE_TRACK"; } # STATUS TITLE...
fail() { echo "FAIL: $1" >&2; exit 1; }

# Waits for TEXT in the newest line of FILE.
expect() { # FILE TEXT [TENTHS OF A SECOND]
    for _ in $(seq "${3:-60}"); do
        if grep -qF -- "$2" < <(tail -n 1 "$1" 2>/dev/null); then return 0; fi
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

# With the adapter, a change is told by its stream, well before the next poll.
play "$(song First)"
start macos MACOS "$work/adapter"
expect "$work/out" "${tab}First${tab}"
expect "$work/out" "Library/Caches/sona/art-"
play "$(song Second)"
expect "$work/out" "${tab}Second${tab}" 30
play ''
expect "$work/out" "stopped${tab}" 30
say toggle
expect "$FAKE_LOG" 'send 2'
say 'source spotify'
expect "$work/out" "${tab}Spotify${tab}"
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

# A paused player is asked again only after many seconds, so a change seen at once was told. What a
# track is called is never taken as a command.
track paused First
start linux LINUX
expect "$work/out" "${tab}First${tab}"
track paused Second toggle
expect "$work/out" "${tab}Second toggle${tab}" 30
if grep -q play-pause "$FAKE_LOG" 2>/dev/null; then fail "a track's title was run as a command"; fi
# A seek is not told, so the player is looked at again a second after it.
say 'seek 5000'
expect "$FAKE_LOG" 'position 5.000'
expect "$work/out" "${tab}5000${tab}200000${tab}" 30
# Twenty changes in two seconds are not twenty looks, and the last one still shows.
: >"$FAKE_ASKED"
for i in $(seq 20); do
    track paused "Busy $i"
    sleep 0.1
done
expect "$work/out" "${tab}Busy 20${tab}" 30
if [ "$(wc -l <"$FAKE_ASKED")" -gt 8 ]; then fail "a busy player was asked $(wc -l <"$FAKE_ASKED") times"; fi
# The listener goes with the helper: the next change wakes the loop, which finds its script gone.
stop
track paused Third
for _ in $(seq 60); do
    pgrep -f "$work/bin/playerctl" >/dev/null || break
    sleep 0.1
done
if pgrep -f "$work/bin/playerctl" >/dev/null; then fail "the listener outlived the helper"; fi

echo "media helpers passed"
