"""A window to drag files from (its left half) and to drop files onto (its right half), standing in
for Explorer.
    dnd.py RECEIVED FILE...
The files must share a folder. Dropping writes the addresses received to RECEIVED. Both halves
speak OLE, as Explorer does, rather than rely on what Windows adds for simpler programs (a drop
source, and the files to a window that only accepts them), which Wine does not.
"""
import ctypes
import sys
import uuid
from ctypes import wintypes as w
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))

from harness import win32  # noqa: E402

WIDTH, HEIGHT = 300, 120
DROPEFFECT_COPY = 1
CF_HDROP, DVASPECT_CONTENT, TYMED_HGLOBAL = 15, 1, 1
DRAGDROP_S_DROP, DRAGDROP_S_CANCEL, DRAGDROP_S_USEDEFAULTCURSORS = 0x40100, 0x40101, 0x40102
E_NOINTERFACE = ctypes.c_long(0x80004002).value
IUNKNOWN = "00000000-0000-0000-C000-000000000046"
received, files = Path(sys.argv[1]), sys.argv[2:]
pressed = None


class FORMATETC(ctypes.Structure):
    _fields_ = [("cfFormat", w.WORD), ("ptd", ctypes.c_void_p), ("dwAspect", w.DWORD), ("lindex", w.LONG),
                ("tymed", w.DWORD)]


class STGMEDIUM(ctypes.Structure):
    _fields_ = [("tymed", w.DWORD), ("hGlobal", ctypes.c_void_p), ("pUnkForRelease", ctypes.c_void_p)]


# ---- COM ----

def guid(text):
    return (ctypes.c_ubyte * 16).from_buffer_copy(uuid.UUID(text).bytes_le)


def method(object_, index, result, *arguments):
    """A method of a COM object, by its place in the object's table."""
    table = ctypes.cast(object_, ctypes.POINTER(ctypes.POINTER(ctypes.c_void_p))).contents
    return ctypes.WINFUNCTYPE(result, ctypes.c_void_p, *arguments)(table[index])


def com_object(interface, methods):
    """An object of the COM `interface`, which lives as long as the program. `methods` are those
    after IUnknown's, each as (argument types, function)."""
    this = ctypes.c_void_p
    known = (bytes(guid(IUNKNOWN)), bytes(guid(interface)))

    def query_interface(self, kind, out):
        found = ctypes.string_at(kind, 16) in known
        out[0] = self if found else None
        return 0 if found else E_NOINTERFACE

    def stay(self):  # the count of references, which is never let go
        return 1

    functions = [ctypes.WINFUNCTYPE(ctypes.c_long, this, this, ctypes.POINTER(this))(query_interface),
                 ctypes.WINFUNCTYPE(w.ULONG, this)(stay), ctypes.WINFUNCTYPE(w.ULONG, this)(stay),
                 *(ctypes.WINFUNCTYPE(ctypes.c_long, this, *kinds)(function) for kinds, function in methods)]
    table = (this * len(functions))(*[ctypes.cast(function, this) for function in functions])
    made = ctypes.pointer(ctypes.cast(table, this))  # an object is a pointer to its table of methods
    made.keep = functions, table
    return made


# ---- Dragging from the left half ----

def data_object(window):
    """The files as Explorer hands them over: the shell's own IDataObject for them."""
    shell_folder = guid("000214E6-0000-0000-C000-000000000046")
    data_object_kind = guid("0000010E-0000-0000-C000-000000000046")
    folder, children = ctypes.c_void_p(), []
    for path in files:
        full, child = ctypes.c_void_p(), ctypes.c_void_p()
        win32.shell32.SHParseDisplayName(str(path), None, ctypes.byref(full), 0, None)
        win32.shell32.SHBindToParent(full, ctypes.byref(shell_folder), ctypes.byref(folder), ctypes.byref(child))
        children.append(child)  # points into `full`, which is kept until the process ends
    items = (ctypes.c_void_p * len(children))(*children)
    data = ctypes.c_void_p()
    get_ui_object_of = method(folder, 10, ctypes.c_long, w.HWND, w.UINT, ctypes.POINTER(ctypes.c_void_p),
                              ctypes.c_void_p, ctypes.c_void_p, ctypes.POINTER(ctypes.c_void_p))
    get_ui_object_of(folder, window, len(children), items, ctypes.byref(data_object_kind), None, ctypes.byref(data))
    return data


def drop_source():
    """An IDropSource whose drag ends as the button comes up, or on Escape."""
    def query_continue_drag(self, escape, keys):
        if escape:
            return DRAGDROP_S_CANCEL
        return 0 if keys & win32.MK_LBUTTON else DRAGDROP_S_DROP

    def give_feedback(self, effect):
        return DRAGDROP_S_USEDEFAULTCURSORS

    return com_object("00000121-0000-0000-C000-000000000046",
                      [((w.BOOL, w.DWORD), query_continue_drag), ((w.DWORD,), give_feedback)])


# ---- Dropping onto the right half ----

def receive(data):
    """Writes the addresses of the files `data` offers."""
    wanted, medium = FORMATETC(CF_HDROP, None, DVASPECT_CONTENT, -1, TYMED_HGLOBAL), STGMEDIUM()
    get_data = method(data, 3, ctypes.c_long, ctypes.POINTER(FORMATETC), ctypes.POINTER(STGMEDIUM))
    if get_data(data, ctypes.byref(wanted), ctypes.byref(medium)) != 0:
        return
    names = []
    for index in range(win32.shell32.DragQueryFileW(medium.hGlobal, 0xFFFFFFFF, None, 0)):
        name = ctypes.create_unicode_buffer(win32.shell32.DragQueryFileW(medium.hGlobal, index, None, 0) + 1)
        win32.shell32.DragQueryFileW(medium.hGlobal, index, name, len(name))
        names.append(name.value)
    win32.ole32.ReleaseStgMedium(ctypes.byref(medium))
    received.write_text("".join(f"{Path(name).as_uri()}\n" for name in names))


def drop_target(window):
    """An IDropTarget for the right half of `window`."""
    effect_out = ctypes.POINTER(w.DWORD)
    point = ctypes.c_longlong  # a POINTL passed by value on 64-bit Windows: x is the low half

    def take(effect):
        effect[0] = DROPEFFECT_COPY
        return 0

    def drag_enter(self, data, keys, at, effect):
        return take(effect)

    def drag_over(self, keys, at, effect):
        return take(effect)

    def drag_leave(self):
        return 0

    def drop(self, data, keys, at, effect):
        spot = w.POINT(ctypes.c_long(at & 0xFFFFFFFF).value, at >> 32)
        win32.user32.ScreenToClient(window, ctypes.byref(spot))
        if spot.x >= WIDTH // 2:
            receive(data)
        return take(effect)

    return com_object("00000122-0000-0000-C000-000000000046",
                      [((ctypes.c_void_p, w.DWORD, point, effect_out), drag_enter),
                       ((w.DWORD, point, effect_out), drag_over),
                       ((), drag_leave),
                       ((ctypes.c_void_p, w.DWORD, point, effect_out), drop)])


# ---- The window ----

def on_message(window, message, wparam, lparam):
    global pressed
    x, y = ctypes.c_short(lparam & 0xFFFF).value, ctypes.c_short(lparam >> 16 & 0xFFFF).value
    if message == win32.WM_LBUTTONDOWN and x < WIDTH // 2:
        pressed = (x, y)
        win32.user32.SetCapture(window)
    elif message == win32.WM_MOUSEMOVE and pressed and wparam & win32.MK_LBUTTON:
        if abs(x - pressed[0]) + abs(y - pressed[1]) > 4:
            pressed = None
            win32.user32.ReleaseCapture()
            effect = w.DWORD()
            win32.ole32.DoDragDrop(data_object(window), source, DROPEFFECT_COPY, ctypes.byref(effect))
    elif message == win32.WM_LBUTTONUP:
        pressed = None
        win32.user32.ReleaseCapture()
    else:
        return None
    return 0


win32.user32.SetProcessDpiAwarenessContext(win32.PER_MONITOR_AWARE_V2)
win32.ole32.OleInitialize(None)
source = drop_source()
area = (20, win32.user32.GetSystemMetrics(1) - HEIGHT - 100, WIDTH, HEIGHT)
window = win32.make_window("feature-dnd", on_message, area)
target = drop_target(window)
win32.ole32.RegisterDragDrop(window, target)
win32.run_messages()
