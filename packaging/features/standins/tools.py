#!/usr/bin/env python3
"""Stands in for the programs SONA runs, by the name it is installed as: playerctl, curl, zenity,
xdg-open and pw-play.

In the folder $SONA_TEST_DIR it reads player.json (the track), release.json (the latest release),
cover.png (a cover kept on a server) and chooser.json (the files picked), and appends each call to
calls.jsonl.
"""
import json
import os
import shutil
import sys
from pathlib import Path

WORK = Path(os.environ["SONA_TEST_DIR"])
TRACK_FIELDS = ("status", "title", "artist", "position", "length", "art")


def load(name, default=None):
    try:
        return json.loads((WORK / name).read_text())
    except FileNotFoundError:
        return default


def save(name, value):
    partial = WORK / f".{name}"
    partial.write_text(json.dumps(value))
    partial.replace(WORK / name)


def playerctl(args):
    if args and args[0].startswith("--player="):
        args = args[1:]
    track = load("player.json")
    if track is None:
        sys.exit(1)  # no player is running
    if args[0] == "metadata":
        print("\x1f".join(str(track.get(field, "")) for field in TRACK_FIELDS))
        return
    if args[0] == "play-pause":
        track["status"] = "paused" if track["status"] == "playing" else "playing"
    elif args[0] == "position":
        track["position"] = int(float(args[1]) * 1_000_000)
    save("player.json", track)


def curl(args):
    url = args[-1]
    source = WORK / ("release.json" if "/releases/latest" in url else "cover.png")
    if not source.exists():
        sys.exit(22)  # curl's code for an HTTP error
    if "-o" in args:
        shutil.copyfile(source, args[args.index("-o") + 1])
    else:
        sys.stdout.write(source.read_text())


def zenity(args):
    paths = load("chooser.json")
    if not paths:
        sys.exit(1)  # the user cancelled
    separator = next((a.split("=", 1)[1] for a in args if a.startswith("--separator=")), "|")
    print(separator.join(paths))


def main():
    name = Path(sys.argv[0]).name
    args = sys.argv[1:]
    if not (name == "playerctl" and "metadata" in args):  # asked every second
        with open(WORK / "calls.jsonl", "a") as log:
            log.write(json.dumps({"program": name, "args": args}) + "\n")
    handler = {"playerctl": playerctl, "curl": curl, "zenity": zenity}.get(name)
    if handler:
        handler(args)


if __name__ == "__main__":
    main()
