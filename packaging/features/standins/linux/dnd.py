"""A window to drag files from (its left half) and to drop files onto (its right half), standing in
for a file manager.
    dnd.py RECEIVED FILE...
Dropping writes the addresses received to RECEIVED.
"""
import sys
from pathlib import Path

import gi

gi.require_version("Gdk", "3.0")  # else the newest GDK, which GTK 3 can't share a program with
gi.require_version("Gtk", "3.0")
from gi.repository import Gdk, Gtk  # noqa: E402

received, files = Path(sys.argv[1]), sys.argv[2:]
uri_list = [Gtk.TargetEntry.new("text/uri-list", 0, 0)]

# A popup, which no window manager places: GTK refuses a drop on a window it takes to be somewhere
# else, as it can a managed one the manager has not yet told where it is.
window = Gtk.Window(type=Gtk.WindowType.POPUP, title="feature-dnd")
window.set_size_request(300, 120)
window.move(20, 600)
halves = Gtk.Box(homogeneous=True)
window.add(halves)
source, target = Gtk.EventBox(), Gtk.EventBox()
for half, text in ((source, "drag from here"), (target, "drop here")):
    half.add(Gtk.Label(label=text))
    halves.pack_start(half, True, True, 0)

source.drag_source_set(Gdk.ModifierType.BUTTON1_MASK, uri_list, Gdk.DragAction.COPY)
source.connect("drag-data-get", lambda *a: a[2].set_uris([Path(f).as_uri() for f in files]))
target.drag_dest_set(Gtk.DestDefaults.ALL, uri_list, Gdk.DragAction.COPY)
target.connect("drag-data-received", lambda *a: received.write_text("\n".join(a[4].get_uris()) + "\n"))

window.connect("destroy", Gtk.main_quit)
window.show_all()
Gtk.main()
