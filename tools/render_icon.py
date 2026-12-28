#!/usr/bin/env python3
"""Renders the app icon from packaging/icon/blood-island.svg.

Writes packaging/icon/blood-island.png (1024 px, the source of the macOS icon)
and app/res/blood-island.ico (Blood embeds it in the Windows program).
Needs rsvg-convert. Run from anywhere:  python3 tools/render_icon.py
"""
import struct
import subprocess
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
SVG = ROOT / "packaging/icon/blood-island.svg"
PNG = ROOT / "packaging/icon/blood-island.png"
ICO = ROOT / "app/res/blood-island.ico"
ICO_SIZES = [16, 24, 32, 48, 64, 128, 256]


def render(size: int) -> bytes:
    command = ["rsvg-convert", "-w", str(size), "-h", str(size), str(SVG)]
    return subprocess.run(command, check=True, capture_output=True).stdout


def ico(images: list[tuple[int, bytes]]) -> bytes:
    """An ICO file whose entries are PNG images, which Windows reads since Vista."""
    header = struct.pack("<HHH", 0, 1, len(images))
    offset = len(header) + 16 * len(images)
    entries, data = b"", b""
    for size, png in images:
        side = 0 if size >= 256 else size  # 0 stands for 256
        entries += struct.pack("<BBBBHHII", side, side, 0, 0, 1, 32, len(png), offset)
        offset += len(png)
        data += png
    return header + entries + data


def main() -> None:
    PNG.write_bytes(render(1024))
    ICO.parent.mkdir(exist_ok=True)
    ICO.write_bytes(ico([(size, render(size)) for size in ICO_SIZES]))


if __name__ == "__main__":
    main()
