"""A window whose text is selected, standing in for a program a person selected text in.
    select.py TEXT
"""
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))

from harness import win32  # noqa: E402

edit = None


def select_all():
    win32.user32.SetFocus(edit)
    win32.user32.SendMessageW(edit, win32.EM_SETSEL, 0, -1)


def on_message(window, message, wparam, lparam):
    if message == win32.WM_SETFOCUS and edit:  # activating the window gives the keyboard back
        select_all()
        return 0
    return None


win32.user32.SetProcessDpiAwarenessContext(win32.PER_MONITOR_AWARE_V2)
window = win32.make_window("feature-select", on_message, (20, 200, 400, 120))
edit = win32.user32.CreateWindowExW(0, "EDIT", sys.argv[1], win32.WS_CHILD | win32.WS_VISIBLE | win32.WS_BORDER,
                                    10, 30, 380, 30, window, None, None, None)
select_all()
win32.run_messages()
