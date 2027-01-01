"""The Windows desktop the features are tried on: the real screen under a plain backdrop, and what a
person does on it. It runs under Wine too, where a few features are missing.

SONA runs some programs by name, which Windows takes only as .exe files: packaging/windows/
feature-test.ps1 builds standins/windows/launcher.c for them and names it in SONA_TEST_LAUNCHER.
Changes to the registry and the Start menu are undone at the end.

Wine differs in ways that the code below and the checks allow for: it cannot draw SONA's window
clear around the island, it sends the wheel only to the program with the keyboard and takes the
keyboard back from a window that has just taken it, it keeps no per-user file types and a
program's menus to itself, it lists no apps or folder windows, it gives SONA's drag no drop source,
it goes on showing a closed window for a while, and once a file chooser has closed it can leave the
pointer where it was.
"""
import contextlib
import ctypes
import os
import shutil
import struct
import subprocess
import sys
import winreg
from ctypes import wintypes as w
from pathlib import Path
from types import SimpleNamespace

from . import desktop, wait, win32

STANDINS = Path(__file__).resolve().parent.parent / "standins"
PYTHON = Path(sys.executable)
WINDOWLESS_PYTHON = PYTHON.with_name("pythonw.exe")
MESSAGE_CLASS = "SonaMessageWindow"  # SONA_WINDOW_CLASS in app/native/windows/win.h
ISLAND_CLASS = "BloodUiWindowClass"  # the island and Settings; only the island never takes focus
TRAY_MESSAGE = win32.WM_APP + 1  # SONA_WM_TRAY there
RUN_KEY = r"Software\Microsoft\Windows\CurrentVersion\Run"
CLASSES = r"Software\Classes"
POWERSHELL = Path(os.environ.get("SystemRoot", r"C:\Windows")) / "System32/WindowsPowerShell/v1.0/powershell.exe"
DOCUMENT_CLASS = "SonaFeatureDocument"
KEYS = {"ctrl": 0x11, "alt": 0x12, "shift": 0x10, "space": 0x20, "Return": 0x0D, "Escape": 0x1B, "Down": 0x28,
        "Delete": 0x2E}
# The tray menu's entries as app/native/common/menu.c lists them: Wine cannot read them.
MENU_ENTRIES = ("Agent Chat", "Send Clipboard to Agent", "Search", "Show File Shelf", "Add Files…", "Clear Shelf",
                "Settings…", "Check for Updates…", "About SONA", "Quit SONA")


def powershell(script, env, check=True):
    """Runs Windows' own PowerShell with its input closed."""
    return subprocess.run([str(POWERSHELL), "-NoProfile", "-NonInteractive", "-Command", script], input="",
                          env=env, check=check, capture_output=True, encoding="utf-8", errors="replace", timeout=120)


class LoginEntry:
    """SONA's entry among the programs Windows starts at sign-in."""

    def exists(self):
        try:
            with winreg.OpenKey(winreg.HKEY_CURRENT_USER, RUN_KEY) as key:
                winreg.QueryValueEx(key, "SONA")
            return True
        except FileNotFoundError:
            return False


class Catcher:
    """The backdrop under `rect`, counting the clicks that reach it there."""

    def __init__(self, record, rect):
        self.record, self.rect = record, rect
        self.earlier = len(self._lines())

    def _lines(self):
        try:
            return self.record.read_text().splitlines()
        except FileNotFoundError:
            return []

    def clicks(self):
        left, top, width, height = self.rect
        points = (map(int, line.split()) for line in self._lines()[self.earlier:])
        return sum(left <= x < left + width and top <= y < top + height for x, y in points)


class Desktop(desktop.Desktop):
    dnd_script = STANDINS / "windows/dnd.py"
    document_suffix = ".sonaprobe"  # opened by the stand-in, not by Notepad
    web_covers = False  # Windows players hand SONA the cover itself
    clock_missing = "Windows cannot move one program's clock"

    def __init__(self, folder):
        super().__init__()
        win32.user32.SetProcessDpiAwarenessContext(win32.PER_MONITOR_AWARE_V2)
        if win32.user32.GetDpiForSystem() != 96:
            raise RuntimeError("set the display scaling to 100%: the controls are found by position")
        if win32.user32.FindWindowW(MESSAGE_CLASS, None):
            raise RuntimeError("quit SONA first: only one can run at a time")
        self.width, self.height = win32.user32.GetSystemMetrics(0), win32.user32.GetSystemMetrics(1)
        self.folder = folder
        self.undo = []
        self.launcher = Path(os.environ["SONA_TEST_LAUNCHER"])
        self.wine = hasattr(ctypes.windll.ntdll, "wine_get_version")
        self.lists_apps = self.reveals = self.drags_out = self.see_through = not self.wine
        try:
            self.clicks = folder / "clicks.txt"
            self.spawn([str(PYTHON), str(STANDINS / "windows/backdrop.py"), str(self.clicks)], keep=True)
            if not wait.until(lambda: self.windows("feature-backdrop"), timeout=30):
                raise RuntimeError("the backdrop did not open")
            self._stand_in_for_browser_and_documents()
        except BaseException:
            self.close()
            raise

    def close(self):
        super().close()
        for undo in reversed(self.undo):
            undo()
        self.undo.clear()

    # ---- The app's surroundings ----

    def environment(self, home, work):
        roaming, local = home / "AppData/Roaming", home / "AppData/Local"
        roaming.mkdir(parents=True)
        local.mkdir(parents=True)
        env = {key: value for key, value in os.environ.items() if key != "OPENCODE_CONFIG_CONTENT"}
        env.update(USERPROFILE=str(home), APPDATA=str(roaming), LOCALAPPDATA=str(local), SONA_TEST_DIR=str(work),
                   SONA_TEST_PYTHON=str(PYTHON), SONA_TEST_STANDINS=str(STANDINS),
                   PATH=f"{home / 'bin'};{os.environ['PATH']}")
        return env

    def config_folder(self, home):
        return home / "AppData/Roaming/sona"

    def install_standins(self, home):
        (home / "bin").mkdir()
        # Windows looks for a program in the current folder, where SONA starts, before System32.
        for name in ("powershell.exe", "curl.exe"):
            for folder in (home, home / "bin"):
                shutil.copyfile(self.launcher, folder / name)
        for name in desktop.AGENTS:
            (home / f"bin/{name}.cmd").write_text(
                f'@"%SONA_TEST_PYTHON%" "%SONA_TEST_STANDINS%\\agent.py" --as {name} %*\n', newline="\r\n")

    def add_application(self, app, name, argument):
        """A Start menu entry that opens `argument`, where this desktop lists apps."""
        if not self.lists_apps:
            return False
        for roaming in (os.environ["APPDATA"], app.env["APPDATA"]):  # the shell may follow either profile
            shortcut = Path(roaming) / "Microsoft/Windows/Start Menu/Programs" / f"{name}.lnk"
            shortcut.parent.mkdir(parents=True, exist_ok=True)
            powershell("$s = (New-Object -ComObject WScript.Shell).CreateShortcut($env:SHORTCUT);"
                       "$s.TargetPath = $env:TARGET; $s.Arguments = $env:ARGUMENTS; $s.Save()",
                       {**os.environ, "SHORTCUT": str(shortcut), "TARGET": str(WINDOWLESS_PYTHON),
                        "ARGUMENTS": f'"{STANDINS / "tools.py"}" --work "{app.work}" --as xdg-open {argument}'})
            self.undo.append(lambda made=shortcut: made.unlink(missing_ok=True))
        wait.settle(3.0)  # the Start menu takes a moment to list it
        return True

    def clock(self, work, env):
        return None

    def check_media_helper(self, t, app):
        """Runs, with Windows' own PowerShell, the media helper SONA started its stand-in with."""
        name = "Windows' own PowerShell runs the media helper SONA starts"
        if self.wine:
            return t.skip(name, "Wine has no PowerShell")
        script = wait.until(app.media_script)
        if not script:
            return t.check(name, False, "SONA never started it")
        run = powershell(script, app.env, check=False)  # with its input closed it reports once
        report = run.stdout.split("\n")[0]
        t.check(name, report.split("\t")[0] in ("playing", "paused", "stopped"), report or run.stderr[-300:])

    def run_standin(self, script, *args):
        return self.spawn([str(PYTHON), str(script), *map(str, args)])

    def _set_value(self, hive, key, name, value):
        """Sets a registry value. At the end it is put back, and the keys made for it are removed:
        one left empty would hide the machine's own."""
        parts = key.split("\\")
        made = []  # deepest first
        for depth in range(len(parts), 0, -1):
            path = "\\".join(parts[:depth])
            try:
                winreg.OpenKey(hive, path).Close()
                break
            except FileNotFoundError:
                made.append(path)
        with winreg.CreateKey(hive, key) as handle:
            try:
                before = winreg.QueryValueEx(handle, name)
            except FileNotFoundError:
                before = None
            winreg.SetValueEx(handle, name, 0, winreg.REG_SZ, value)

        def restore():
            with winreg.CreateKey(hive, key) as handle:
                if before:
                    winreg.SetValueEx(handle, name, 0, before[1], before[0])
                else:
                    winreg.DeleteValue(handle, name)
            for path in made:
                with contextlib.suppress(OSError):  # something else has been put in it
                    winreg.DeleteKey(hive, path)

        self.undo.append(restore)

    def _stand_in_for_browser_and_documents(self):
        """Has Windows hand web addresses and the test's documents to the stand-in."""
        # Windows overlays a user's file types on the machine's; Wine reads only the machine's.
        hive = winreg.HKEY_LOCAL_MACHINE if self.wine else winreg.HKEY_CURRENT_USER
        command = f'"{WINDOWLESS_PYTHON}" "{STANDINS / "tools.py"}" --as xdg-open "%1"'
        for kind in ("http", "https", DOCUMENT_CLASS):
            self._set_value(hive, rf"{CLASSES}\{kind}\shell\open\command", "", command)
        for kind in ("http", "https"):
            self._set_value(hive, rf"{CLASSES}\{kind}", "URL Protocol", "")
        self._set_value(hive, rf"{CLASSES}\{self.document_suffix}", "", DOCUMENT_CLASS)
        # A browser chosen in Settings keeps web addresses, and then they cannot be caught.
        answer, size = ctypes.create_unicode_buffer(1024), w.DWORD(1024)
        asked = win32.shlwapi.AssocQueryStringW(0, 1, "https", "open", answer, ctypes.byref(size))
        self.opens_links = asked == 0 and "tools.py" in answer.value

    # ---- The tray ----

    def tray(self, app):
        """The taskbar is the tray: there is nothing to start."""

    def _open_menu(self, app):
        """Opens the tray icon's menu as a right click on the icon does: its window, or None."""
        window = win32.user32.FindWindowW(MESSAGE_CLASS, None)
        win32.user32.AllowSetForegroundWindow(app.process.pid)
        at = (self.width - 120) | (self.height - 80) << 16
        win32.user32.PostMessageW(window, TRAY_MESSAGE, at, win32.WM_CONTEXTMENU | 1 << 16)
        return wait.until(lambda: next(
            (p for p in win32.top_windows()
             if win32.class_name(p) == "#32768" and win32.process_of(p) == app.process.pid), None))

    def _entries(self, popup):
        """The menu in the window `popup`, and the labels of its entries."""
        menu = win32.user32.SendMessageW(popup, win32.MN_GETHMENU, 0, 0)
        labels = []
        for index in range(win32.user32.GetMenuItemCount(menu)):
            text = ctypes.create_unicode_buffer(128)
            win32.user32.GetMenuStringW(menu, index, text, len(text), 0x400)  # by position
            labels.append(text.value)
        return menu, labels

    def _press_in_menu(self, popup, *keys):
        """Keys given to the menu itself, whatever has the keyboard."""
        for key in keys:
            win32.user32.PostMessageW(popup, win32.WM_KEYDOWN, KEYS[key], 0)
            wait.settle(0.1)

    def tray_shown(self, app):
        """Whether the taskbar has SONA's icon, or None where that cannot be asked."""
        if self.wine:
            return None
        window = win32.user32.FindWindowW(MESSAGE_CLASS, None)
        identifier = win32.NOTIFYICONIDENTIFIER(cbSize=ctypes.sizeof(win32.NOTIFYICONIDENTIFIER), hWnd=window,
                                                uID=1)
        return win32.shell32.Shell_NotifyIconGetRect(ctypes.byref(identifier), ctypes.byref(w.RECT())) == 0

    def tray_menu(self, app):
        """The labels of the tray menu, or None where another program cannot read them."""
        popup = self._open_menu(app)
        if not popup:
            return []
        labels = None if self.wine else [label for label in self._entries(popup)[1] if label]
        self._press_in_menu(popup, "Escape")
        return labels

    def tray_click(self, app, label):
        popup = self._open_menu(app)
        if popup and self.wine:  # the keyboard passes over separators, so this counts the entries
            self._press_in_menu(popup, *["Down"] * (MENU_ENTRIES.index(label) + 1), "Return")
        elif popup:
            menu, labels = self._entries(popup)
            if label in labels:
                rect = w.RECT()
                win32.user32.GetMenuItemRect(None, menu, labels.index(label), ctypes.byref(rect))
                self.click((rect.left + rect.right) // 2, (rect.top + rect.bottom) // 2)
        wait.settle(0.8)

    # ---- Login items, files and folders ----

    def is_installed(self, program):
        """Whether SONA runs from where the setup program puts it, its licences beside it."""
        return (program.parent / "licenses").is_dir()

    def start_at_login_entry(self, home):
        self.undo.append(lambda: subprocess.run(["reg", "delete", rf"HKCU\{RUN_KEY}", "/v", "SONA", "/f"],
                                                capture_output=True))
        return LoginEntry()

    def revealed(self, app, folder):
        """Whether a folder window opened, which is closed again."""
        opened = wait.until(lambda: [x for x in win32.top_windows() if win32.class_name(x) == "CabinetWClass"],
                            timeout=15)
        for window in opened:
            win32.user32.PostMessageW(window, win32.WM_CLOSE, 0, 0)
        return bool(opened)

    @contextlib.contextmanager
    def holding(self, keys):
        """Holds a global shortcut such as "alt+v", as another program might."""
        *modifiers, key = keys.split("+")
        mask = sum({"alt": win32.MOD_ALT, "ctrl": win32.MOD_CONTROL, "shift": win32.MOD_SHIFT}[name]
                   for name in modifiers)
        if not win32.user32.RegisterHotKey(None, 1, mask, ord(key.upper())):
            raise ctypes.WinError(ctypes.get_last_error())
        try:
            yield
        finally:
            win32.user32.UnregisterHotKey(None, 1)

    @contextlib.contextmanager
    def picking(self, app, paths):
        """Picks `paths` in the file chooser that opens inside the block."""
        chooser = SimpleNamespace(opened=False)
        yield chooser
        dialog = wait.until(lambda: next(
            (d for d in win32.top_windows()
             if win32.class_name(d) == "#32770" and win32.process_of(d) == app.process.pid), None))
        chooser.opened = bool(dialog)
        if not dialog:
            return
        wait.settle(1.0)
        boxes = [c for c in win32.children(dialog)
                 if win32.class_name(c) == "Edit" and win32.user32.IsWindowVisible(c)]
        if boxes:  # the file name box is the last
            left, top, width, height = win32.client_area(boxes[-1])
            self.click(left + width // 2, top + height // 2)
        names = [str(path) for path in paths]
        self.type(" ".join(f'"{name}"' for name in names) if len(names) > 1 else names[0])
        self.key("Return")
        wait.until(lambda: not win32.user32.IsWindowVisible(dialog))

    def select(self, text):
        """Selects `text` in another program, which then has the keyboard."""
        self.run_standin(STANDINS / "windows/select.py", text)
        left, top, width, _ = wait.until(lambda: self.window("feature-select"), timeout=15)
        self.click(left + width // 2, top + 5)  # above the text, so that it stays selected
        wait.settle(0.5)

    # ---- The screen ----

    def region(self, left, top, width, height):
        """The pixels of a rectangle, as a list of (r, g, b) row by row."""
        screen = win32.user32.GetDC(None)
        memory = win32.gdi32.CreateCompatibleDC(screen)
        header = win32.BITMAPINFOHEADER(biSize=ctypes.sizeof(win32.BITMAPINFOHEADER), biWidth=width,
                                        biHeight=-height, biPlanes=1, biBitCount=32)
        bits = ctypes.c_void_p()
        bitmap = win32.gdi32.CreateDIBSection(screen, ctypes.byref(header), 0, ctypes.byref(bits), None, 0)
        previous = win32.gdi32.SelectObject(memory, bitmap)
        win32.gdi32.BitBlt(memory, 0, 0, width, height, screen, left, top, win32.SRCCOPY | win32.CAPTUREBLT)
        win32.gdi32.GdiFlush()
        data = ctypes.string_at(bits, width * height * 4)
        win32.gdi32.SelectObject(memory, previous)
        win32.gdi32.DeleteObject(bitmap)
        win32.gdi32.DeleteDC(memory)
        win32.user32.ReleaseDC(None, screen)
        return [(data[i + 2], data[i + 1], data[i]) for i in range(0, len(data), 4)]

    def shows_desktop(self, x, y):
        return super().shows_desktop(x, y) or self.wine and self.pixel(x, y) == self._unpainted()

    def _island(self):
        """The island's window, or None."""
        return next((window for window in win32.top_windows()
                     if win32.class_name(window) == ISLAND_CLASS
                     and win32.user32.GetWindowLongPtrW(window, win32.GWL_EXSTYLE) & win32.WS_EX_NOACTIVATE), None)

    def _unpainted(self):
        """What Wine paints around the island, having no DirectComposition to draw its window clear:
        the colour of the window's top left corner, which neither the island nor Settings reaches."""
        window = self._island()
        if not window:
            return None
        left, top, _, _ = win32.client_area(window)
        return self.pixel(left + 1, top + 1)

    # ---- Windows ----

    def windows(self, title):
        return [window for window in win32.top_windows() if win32.window_text(window) == title]

    def window(self, title):
        """The (left, top, width, height) of the content of the visible window named `title`."""
        return next(filter(None, map(win32.client_area, self.windows(title))), None)

    def close_window(self, title):
        for window in self.windows(title):
            win32.user32.PostMessageW(window, win32.WM_CLOSE, 0, 0)

    def resize_window(self, title, height):
        """Makes the window's content `height` tall, its top at the top of the screen."""
        for window in self.windows(title):
            frame, content = w.RECT(), w.RECT()
            win32.user32.GetWindowRect(window, ctypes.byref(frame))
            win32.user32.GetClientRect(window, ctypes.byref(content))
            border = frame.bottom - frame.top - content.bottom
            win32.user32.SetWindowPos(window, None, frame.left, 0, frame.right - frame.left, height + border,
                                      win32.SWP_NOZORDER | win32.SWP_NOACTIVATE)

    def catcher(self, rect):
        return Catcher(self.clicks, rect)

    # ---- The pointer and the keys ----

    def _send(self, **input_):
        event = win32.INPUT(**input_)
        win32.user32.SendInput(1, ctypes.byref(event), ctypes.sizeof(event))

    def _mouse(self, flags, data=0):
        self._send(type=win32.INPUT_MOUSE, mi=win32.MOUSEINPUT(mouseData=data & 0xFFFFFFFF, dwFlags=flags))

    def _keyboard(self, key=0, flags=0, scan=None):
        scan = win32.user32.MapVirtualKeyW(key, 0) if scan is None else scan
        self._send(type=win32.INPUT_KEYBOARD, ki=win32.KEYBDINPUT(wVk=key, wScan=scan, dwFlags=flags))

    def move(self, x, y):
        win32.user32.SetCursorPos(x, y)
        self._mouse(win32.MOUSEEVENTF_MOVE)

    def button(self, down):
        self._mouse(win32.MOUSEEVENTF_LEFTDOWN if down else win32.MOUSEEVENTF_LEFTUP)

    def _keep_keyboard(self):
        """Under Wine, gives the island the keyboard back: some moments after a window takes it from
        another program, Wine takes it away again and leaves it with the desktop. (Had SONA never
        asked for it, it would still be with the window that had it.)"""
        if not self.wine:
            return
        wait.settle(0.6)  # past the moment it is taken
        island, holder = self._island(), win32.user32.GetForegroundWindow()
        if island and (not holder or win32.class_name(holder) == "#32769"):  # nothing, or the desktop
            win32.user32.SetForegroundWindow(island)
            wait.settle(0.3)

    def closed_by_itself(self, island):
        """Under Wine, the Agent and Search tabs can close the island: they take the keyboard, Wine
        takes it away again some moments later, and Blood UI reads that as the pointer leaving."""
        if not self.wine:
            return False
        wait.settle(0.6)  # past the moment it is taken
        return not island.is_open()

    def key(self, keys):
        """Presses keys such as "ctrl+alt+space" or "Return"."""
        self._keep_keyboard()
        codes = [KEYS.get(name) or ord(name.upper()) for name in keys.split("+")]
        for code in codes:
            self._keyboard(code)
        for code in reversed(codes):
            self._keyboard(code, win32.KEYEVENTF_KEYUP)
        wait.settle(0.3)

    def type(self, text):
        self._keep_keyboard()
        for unit in struct.unpack(f"<{len(text.encode('utf-16-le')) // 2}H", text.encode("utf-16-le")):
            self._keyboard(flags=win32.KEYEVENTF_UNICODE, scan=unit)
            self._keyboard(flags=win32.KEYEVENTF_UNICODE | win32.KEYEVENTF_KEYUP, scan=unit)
            wait.settle(0.025)
        wait.settle(0.2)

    def scroll(self, x, y, down):
        """Turns the wheel at (x, y) far enough to reach the end of a page, or its start."""
        self._keep_keyboard()
        self.move(x, y)
        for _ in range(40):
            self._mouse(win32.MOUSEEVENTF_WHEEL, -120 if down else 120)
            wait.settle(0.005)
        wait.settle(0.6)

    def swipe(self, forward):
        """A sideways two-finger swipe over the island: turns of the tilt wheel finer than a notch,
        as a touchpad sends them. Turning it right goes forward, to the tab on the right."""
        delta = 100 if forward else -100
        at = w.POINT()
        win32.user32.GetCursorPos(ctypes.byref(at))
        for _ in range(6):
            if self.wine:  # it would send the wheel to the program with the keyboard, not to the island
                win32.user32.PostMessageW(self._island(), win32.WM_MOUSEHWHEEL, (delta & 0xFFFF) << 16,
                                          at.y << 16 | at.x)
            else:
                self._mouse(win32.MOUSEEVENTF_HWHEEL, delta)
            wait.settle(0.03)
        wait.settle(1.0)

    # ---- The clipboard ----

    def _open_clipboard(self, owner=None):
        if not wait.until(lambda: win32.user32.OpenClipboard(owner), timeout=5, step=0.05):
            raise RuntimeError("another program kept the clipboard open")

    def _set_clipboard(self, *formats):
        owner = win32.user32.CreateWindowExW(0, "STATIC", None, 0, 0, 0, 0, 0, win32.HWND_MESSAGE, None, None, None)
        try:
            self._open_clipboard(owner)
            win32.user32.EmptyClipboard()
            for kind, data in formats:
                handle = win32.kernel32.GlobalAlloc(win32.GMEM_MOVEABLE, len(data))
                ctypes.memmove(win32.kernel32.GlobalLock(handle), data, len(data))
                win32.kernel32.GlobalUnlock(handle)
                win32.user32.SetClipboardData(kind, handle)
            win32.user32.CloseClipboard()
        finally:  # without an owner it is not asked to give the data up, which would wait on us
            win32.user32.DestroyWindow(owner)
        wait.settle(1.0)  # the app notices a change in its own time

    @staticmethod
    def _text(text):
        return (text.replace("\n", "\r\n") + "\0").encode("utf-16-le")

    def copy(self, data, kind=None):
        """Copies text, or with `kind` "image/png" a picture."""
        if kind:
            self._set_clipboard((win32.user32.RegisterClipboardFormatW("PNG"), data))
        else:
            self._set_clipboard((win32.CF_UNICODETEXT, self._text(data)))

    def copy_files(self, paths):
        names = "".join(f"{path}\0" for path in paths) + "\0"
        dropfiles = struct.pack("<IiiII", 20, 0, 0, 0, 1)  # DROPFILES: the wide names start at 20
        self._set_clipboard((win32.CF_HDROP, dropfiles + names.encode("utf-16-le")))

    def copy_password(self, text):
        excluded = win32.user32.RegisterClipboardFormatW("ExcludeClipboardContentFromMonitorProcessing")
        self._set_clipboard((win32.CF_UNICODETEXT, self._text(text)), (excluded, b"\0\0\0\0"))

    def clipboard(self, kind="UTF8_STRING"):
        format_ = win32.CF_UNICODETEXT if kind == "UTF8_STRING" else win32.user32.RegisterClipboardFormatW("PNG")
        self._open_clipboard()
        try:
            handle = win32.user32.GetClipboardData(format_)
            if not handle:
                return b""
            data = ctypes.string_at(win32.kernel32.GlobalLock(handle), win32.kernel32.GlobalSize(handle))
            win32.kernel32.GlobalUnlock(handle)
        finally:
            win32.user32.CloseClipboard()
        if format_ == win32.CF_UNICODETEXT:
            return data.decode("utf-16-le").split("\0")[0].replace("\r\n", "\n").encode()
        return data
