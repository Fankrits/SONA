"""Writes app/icons.blood from the Phosphor SVGs, so the path data is never retyped.

Download the icons outside the repository, then run from the repository root:

    npm pack @phosphor-icons/core@2.1.1 --pack-destination /tmp
    tar -xzf /tmp/phosphor-icons-core-2.1.1.tgz -C /tmp
    python3 tools/gen_icons.py /tmp/package/assets app/icons.blood
"""
import re
import sys

assets, out = sys.argv[1], sys.argv[2]
ICONS = [  # (Blood variant, weight, file stem)
    ("Music", "fill", "music-notes-fill"),
    ("Timer", "fill", "timer-fill"),
    ("Gear", "fill", "gear-six-fill"),
    ("Play", "fill", "play-fill"),
    ("Pause", "fill", "pause-fill"),
    ("SkipBack", "fill", "skip-back-fill"),
    ("SkipForward", "fill", "skip-forward-fill"),
    ("Reset", "bold", "arrow-counter-clockwise-bold"),
    ("Power", "bold", "power-bold"),
    ("Bell", "fill", "bell-ringing-fill"),
    ("Note", "fill", "music-note-fill"),
    ("Tray", "fill", "tray-fill"),
    ("Broadcast", "fill", "broadcast-fill"),
    ("Close", "bold", "x-bold"),
    ("Plus", "bold", "plus-bold"),
    ("Minus", "bold", "minus-bold"),
    ("Trash", "fill", "trash-fill"),
    ("File", "fill", "file-fill"),
    ("Info", "fill", "info-fill"),
    ("Window", "fill", "app-window-fill"),
    ("Paperclip", "bold", "paperclip-bold"),
    ("Clipboard", "fill", "clipboard-text-fill"),
    ("Pin", "bold", "push-pin-bold"),
    ("Pinned", "fill", "push-pin-fill"),
]

paths = []
for variant, weight, stem in ICONS:
    svg = open(f"{assets}/{weight}/{stem}.svg", encoding="utf-8").read()
    assert 'viewBox="0 0 256 256"' in svg, stem
    body = re.fullmatch(r'<svg [^>]*>(.*)</svg>\s*', svg, re.S).group(1)
    found = re.fullmatch(r'<path d="([MmLlHhVvCcSsQqTtAaZz0-9 ,.\-]+)"/>', body)
    assert found, f"unexpected markup in {stem}: {body[:80]}"
    paths.append((variant, stem, found.group(1)))

lines = [
    "/// Icons from Phosphor 2.1.1 (https://phosphoricons.com), MIT licence: see THIRD_PARTY.md.",
    "/// Each is a single path on a 256 by 256 canvas, drawn white and dimmed by opacity.",
    "namespace island",
    "",
    "@derive(Copy, Eq, Hash, Show)",
    "pub enum Icon {",
]
lines += [f"    {v}" for v, _, _ in paths]
lines += [
    "}",
    "",
    f"pub const ALL_ICONS: [island.Icon; {len(paths)}] = [",
    "    " + ", ".join(f".{v}" for v, _, _ in paths),
    "]",
    "",
    "/// The SVG document for `icon`.",
    "pub fn icon_svg(icon: island.Icon) -> str {",
    "    let path = island.icon_path(icon)",
    '    "<svg xmlns=\\"http://www.w3.org/2000/svg\\" viewBox=\\"0 0 256 256\\"><path fill=\\"#ffffff\\" d=\\"${path}\\"/></svg>"',
    "}",
    "",
    "priv fn icon_path(icon: island.Icon) -> str {",
    "    match icon {",
]
for v, stem, d in paths:
    lines.append(f"        // {stem}")
    lines.append(f'        .{v} => r"{d}"')
lines += ["    }", "}", ""]
open(out, "w", encoding="utf-8").write("\n".join(lines))
print(f"wrote {len(paths)} icons")
