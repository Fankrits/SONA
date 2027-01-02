#!/usr/bin/env python3
"""Stands in for the programs SONA runs, by the name it is installed as or is given with `--as`:
playerctl, curl, zenity, xdg-open, pw-play, and on Windows powershell.

In the folder $SONA_TEST_DIR (or `--work`) it reads player.json (the track), release.json (the
latest release), cover.png (a cover kept on a server) and chooser.json (the files picked), and
appends each call to calls.jsonl. What the music player is asked is logged as
`player COMMAND SOURCE [SECONDS]`, however SONA asked it.
"""
import json
import os
import queue
import shutil
import subprocess
import sys
import threading
import time
from pathlib import Path
from urllib.parse import urlparse
from urllib.request import url2pathname

TRACK_FIELDS = ("status", "title", "artist", "position", "length", "art")


def work():
    return Path(os.environ["SONA_TEST_DIR"])


def load(name, default=None):
    try:
        return json.loads((work() / name).read_text())
    except FileNotFoundError:
        return default


def save(name, value):
    partial = work() / f".{name}"
    partial.write_text(json.dumps(value))
    for _ in range(100):
        try:
            return partial.replace(work() / name)
        except PermissionError:  # Windows, while the harness reads it
            time.sleep(0.02)


def log(program, args):
    with open(work() / "calls.jsonl", "a") as calls:
        calls.write(json.dumps({"program": program, "args": args}) + "\n")


def say(line):
    sys.stdout.buffer.write(f"{line}\n".encode())
    sys.stdout.flush()


def control(track, command, source, seconds=None):
    """What the music player does with a command."""
    log("player", [command, source] + ([] if seconds is None else [seconds]))
    if command == "toggle":
        track["status"] = "paused" if track["status"] == "playing" else "playing"
    elif command == "seek":
        track["position"] = int(seconds * 1_000_000)
    save("player.json", track)


def follow():
    """As `playerctl --follow`: what the player says of itself, whenever that changes."""
    told = None
    while True:
        track = load("player.json") or {}
        facts = " ".join(str(track.get(field, "")) for field in TRACK_FIELDS if field != "position")
        if facts != told:
            told = facts
            say(facts)
        time.sleep(0.05)


def playerctl(args):
    if "--follow" in args:
        follow()
    source = "auto"
    if args and args[0].startswith("--player="):
        source = args.pop(0).split("=", 1)[1]
    track = load("player.json")
    if track is None:
        sys.exit(1)  # no player is running
    if args[0] == "metadata":
        say("\x1f".join(str(track.get(field, "")) for field in TRACK_FIELDS))
    elif args[0] == "position":
        control(track, "seek", source, float(args[1]))
    else:
        control(track, {"play-pause": "toggle"}.get(args[0], args[0]), source)


def curl(args):
    source = work() / ("release.json" if "/releases/latest" in args[-1] else "cover.png")
    if not source.exists():
        sys.exit(22)  # curl's code for an HTTP error
    if "-o" in args:
        shutil.copyfile(source, args[args.index("-o") + 1])
    else:
        say(source.read_text())


def zenity(args):
    paths = load("chooser.json")
    if not paths:
        sys.exit(1)  # the user cancelled
    separator = next((a.split("=", 1)[1] for a in args if a.startswith("--separator=")), "|")
    say(separator.join(paths))


def powershell(args):
    """SONA runs two scripts with PowerShell on Windows: the media helper, stood in for here, and
    the file search, which Windows' own PowerShell runs where there is one (Wine has none)."""
    script = args[args.index("-Command") + 1]
    real = Path(os.environ.get("SystemRoot", "")) / "System32/WindowsPowerShell/v1.0/powershell.exe"
    if "GlobalSystemMediaTransportControlsSessionManager" in script:
        (work() / "media.ps1").write_text(script, encoding="utf-8")  # for the harness to run for real
        media_helper()
    elif real.exists() and not under_wine():
        sys.exit(subprocess.run([str(real), *args]).returncode)
    elif "SYSTEMINDEX" in script:
        file_search()
    else:
        sys.exit(1)


def under_wine():
    import ctypes

    return hasattr(ctypes.windll.ntdll, "wine_get_version")


def media_line(track):
    """A state line of media/windows.blood: the status, title, artist, position and length in
    milliseconds, and the cover's file."""
    if not track:
        return "stopped\t\t\t0\t0\t"
    art = track.get("art", "")
    art = url2pathname(urlparse(art).path) if art.startswith("file:") else ""  # Windows hands SONA a file
    return "\t".join((track["status"], track["title"], track["artist"], str(track["position"] // 1000),
                      str(track["length"] // 1000), art))


def media_helper():
    """Speaks the protocol of media/windows.blood: a state line twice a second, commands on stdin."""
    commands = queue.Queue()

    def read():
        for line in sys.stdin:
            commands.put(line.strip())
        commands.put(None)  # SONA ended

    threading.Thread(target=read, daemon=True).start()
    source = "auto"
    while True:
        track = load("player.json")
        say(media_line(track))
        try:
            command = commands.get(timeout=0.5)
        except queue.Empty:
            continue
        if command is None:
            return
        word, _, value = command.partition(" ")
        if word == "source":
            source = value
        elif track and word == "seek":
            control(track, "seek", source, int(value) / 1000)
        elif track:
            control(track, {"prev": "previous"}.get(word, word), source)


def file_search():
    """What the file search script does without Windows Search: walks the user's folder."""
    query = sys.stdin.readline().strip().lower()
    root = Path(os.environ["USERPROFILE"])
    found = []
    for folder, folders, files in os.walk(root):
        if len(Path(folder).relative_to(root).parts) >= 3:
            folders.clear()
        found += [Path(folder) / name for name in files if query in name.lower()]
    for path in found[:16]:
        say(path)


def main():
    name, args = Path(sys.argv[0]).stem, sys.argv[1:]
    while args[:1] in (["--as"], ["--work"]):
        if args[0] == "--as":
            name = args[1]
        else:
            os.environ["SONA_TEST_DIR"] = args[1]
        args = args[2:]
    if name not in ("playerctl", "powershell"):  # their requests are logged as what they ask
        log(name, args)
    handler = {"playerctl": playerctl, "curl": curl, "zenity": zenity, "powershell": powershell}.get(name)
    if handler:
        handler(args)


if __name__ == "__main__":
    main()
