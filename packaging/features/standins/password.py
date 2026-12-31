"""Owns the clipboard the way a password manager does: the text, marked secret.
    password.py TEXT SECONDS
"""
import select
import sys
import time

from Xlib import X, Xatom, display
from Xlib.protocol import event

text, seconds = sys.argv[1].encode(), float(sys.argv[2])
server = display.Display()
window = server.screen().root.create_window(0, 0, 1, 1, 0, X.CopyFromParent)
clipboard = server.intern_atom("CLIPBOARD")
targets = {name: server.intern_atom(name) for name in ("TARGETS", "UTF8_STRING", "x-kde-passwordManagerHint")}
window.set_selection_owner(clipboard, X.CurrentTime)
server.flush()

end = time.monotonic() + seconds
while time.monotonic() < end:
    if not server.pending_events():
        select.select([server], [], [], 0.1)
        continue
    request = server.next_event()
    if request.type != X.SelectionRequest:
        continue
    target, prop = request.target, request.property or request.target
    if target == targets["TARGETS"]:
        request.requestor.change_property(prop, Xatom.ATOM, 32, list(targets.values()))
    elif target == targets["x-kde-passwordManagerHint"]:
        request.requestor.change_property(prop, target, 8, b"secret")
    elif target == targets["UTF8_STRING"]:
        request.requestor.change_property(prop, target, 8, text)
    else:
        prop = X.NONE
    request.requestor.send_event(event.SelectionNotify(
        time=request.time, requestor=request.requestor, selection=request.selection, target=target,
        property=prop))
    server.flush()
