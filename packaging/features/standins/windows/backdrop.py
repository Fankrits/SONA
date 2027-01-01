"""A plain window over the whole screen, under every other: the background the test expects, and
what a click beside the island lands on.
    backdrop.py CLICKS
Each click on it is appended to CLICKS as "x y" on the screen.
"""
import ctypes
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))

from harness import win32  # noqa: E402
from harness.desktop import BACKGROUND  # noqa: E402

record = Path(sys.argv[1])


def on_message(window, message, wparam, lparam):
    if message == win32.WM_MOUSEACTIVATE:
        return win32.MA_NOACTIVATE  # a click on it leaves the keyboard where it is
    if message == win32.WM_WINDOWPOSCHANGING:  # whatever moves it, it stays underneath
        position = ctypes.cast(lparam, ctypes.POINTER(win32.WINDOWPOS)).contents
        position.hwndInsertAfter = win32.HWND_BOTTOM
        position.flags &= ~win32.SWP_NOZORDER
    if message == win32.WM_LBUTTONDOWN:  # its client area starts at the screen's corner
        x, y = ctypes.c_short(lparam & 0xFFFF).value, ctypes.c_short(lparam >> 16 & 0xFFFF).value
        with open(record, "a") as clicks:
            clicks.write(f"{x} {y}\n")
    return None


win32.user32.SetProcessDpiAwarenessContext(win32.PER_MONITOR_AWARE_V2)
red, green, blue = BACKGROUND
size = (0, 0, win32.user32.GetSystemMetrics(0), win32.user32.GetSystemMetrics(1))
window = win32.make_window("feature-backdrop", on_message, size, colour=red | green << 8 | blue << 16,
                           ex_style=win32.WS_EX_TOOLWINDOW | win32.WS_EX_NOACTIVATE)
win32.user32.SetWindowPos(window, win32.HWND_BOTTOM, 0, 0, 0, 0,
                          win32.SWP_NOMOVE | win32.SWP_NOSIZE | win32.SWP_NOACTIVATE)
win32.run_messages()
