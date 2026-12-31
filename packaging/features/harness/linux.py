"""The Linux desktop the features are tried on: an X server of its own with a window manager, a
compositor and a session bus, and what a person does on it.

Needs Xvfb, xcompmgr, openbox, xdotool, xclip, dbus-daemon, python3-xlib and python3-gi, and
libfaketime for the timer to finish without waiting for it.
"""
import json
import os
import shutil
import subprocess
import sys
import time
from pathlib import Path

from Xlib import X, Xatom, display
from Xlib.error import DisplayError, XError
from Xlib.protocol import event

from . import png, wait

BACKGROUND = (0x2F, 0x4F, 0x6F)
STANDINS = Path(__file__).resolve().parent.parent / "standins"
TOOLS = ("playerctl", "curl", "zenity", "xdg-open", "pw-play")


class Clock:
    """Moves the app's clocks forward, through libfaketime."""

    def __init__(self, work, env, library):
        self.file = work / "clock"
        self.offset = 0
        self.file.write_text("+0\n")
        env.update(LD_PRELOAD=library, FAKETIME_TIMESTAMP_FILE=str(self.file), FAKETIME_NO_CACHE="1")

    def advance(self, seconds):
        self.offset += seconds
        partial = self.file.with_suffix(".new")
        partial.write_text(f"+{self.offset}\n")
        partial.replace(self.file)
        wait.settle(1.0)


class Dnd:
    """The drag-and-drop stand-in's window."""

    def __init__(self, desk, app, files):
        self.received = app.work / "received.txt"
        self.received.unlink(missing_ok=True)
        self.process = desk.spawn([sys.executable, str(STANDINS / "dnd.py"), str(self.received), *map(str, files)],
                                  env=desk.x_env)
        left, top, width, height = wait.until(lambda: desk.window("feature-dnd"), timeout=15)
        self.source = (left + width // 4, top + height // 2)
        self.target = (left + 3 * width // 4, top + height // 2)


class Catcher:
    """A plain window under the island, counting the clicks that reach it."""

    def __init__(self, server, rect):
        root = server.screen().root
        x, y, width, height = rect
        self.server = server
        self.window = root.create_window(x, y, width, height, 0, X.CopyFromParent, override_redirect=True,
                                         event_mask=X.ButtonPressMask)
        self.window.map()
        self.window.configure(stack_mode=X.Below)
        server.sync()
        self.count = 0

    def clicks(self):
        while self.server.pending_events():
            found = self.server.next_event()
            self.count += found.type == X.ButtonPress and found.window.id == self.window.id
        return self.count


class Desktop:
    name = "linux"
    width, height = 1280, 800

    def __init__(self, folder):
        self.folder = folder
        self.processes = []
        self.helpers = []
        self.dnd = None
        try:
            self._start_session()
        except BaseException:
            self.close()
            raise

    def _start_session(self):
        read, write = os.pipe()
        self.spawn(["Xvfb", "-displayfd", str(write), "-screen", "0", f"{self.width}x{self.height}x24",
                    "-noreset", "-nolisten", "tcp"], keep=True, pass_fds=[write])
        os.close(write)
        with os.fdopen(read) as announced:
            self.display = ":" + announced.readline().strip()
        self.server = wait.until(self._connect, timeout=20)  # announced a little before it listens
        if not self.server:
            raise RuntimeError(f"Xvfb did not start on {self.display}")
        bus = self.spawn(["dbus-daemon", "--session", "--nofork", "--print-address=1"], keep=True,
                         stdout=subprocess.PIPE)
        self.bus = bus.stdout.readline().decode().strip()
        self.x_env = {**os.environ, "DISPLAY": self.display}
        self.spawn(["openbox"], keep=True, env=self.x_env)
        self.spawn(["xcompmgr"], keep=True, env=self.x_env)
        wait.settle(1.0)
        self._paint_background()

    def _connect(self):
        try:
            return display.Display(self.display)
        except DisplayError:
            return None

    def _paint_background(self):
        screen = self.server.screen()
        picture = screen.root.create_pixmap(self.width, self.height, screen.root_depth)
        colour = BACKGROUND[0] << 16 | BACKGROUND[1] << 8 | BACKGROUND[2]
        picture.fill_rectangle(picture.create_gc(foreground=colour), 0, 0, self.width, self.height)
        for name in ("_XROOTPMAP_ID", "ESETROOT_PMAP_ID"):  # the compositor paints what this names
            screen.root.change_property(self.server.intern_atom(name), Xatom.PIXMAP, 32, [picture.id])
        screen.root.change_attributes(background_pixmap=picture)
        screen.root.clear_area(0, 0, self.width, self.height)
        self.server.sync()
        wait.settle(0.3)

    def spawn(self, command, keep=False, **options):
        options.setdefault("stdout", subprocess.DEVNULL)
        options.setdefault("stderr", subprocess.DEVNULL)
        process = subprocess.Popen(command, **options)
        (self.processes if keep else self.helpers).append(process)
        return process

    def stop_helpers(self):
        """Ends the stand-ins of one scenario."""
        for process in self.helpers:
            process.terminate()
            process.wait()
        self.helpers.clear()
        self.dnd = None

    def close(self):
        self.stop_helpers()
        for process in reversed(self.processes):
            process.terminate()
            try:
                process.wait(5)
            except subprocess.TimeoutExpired:
                process.kill()

    # ---- The app's surroundings ----

    def environment(self, home, work):
        runtime = home / "run"
        runtime.mkdir(mode=0o700)
        env = {key: value for key, value in os.environ.items()
               if key not in ("WAYLAND_DISPLAY", "XDG_SESSION_TYPE", "XDG_CURRENT_DESKTOP")}
        env.update(DISPLAY=self.display, DBUS_SESSION_BUS_ADDRESS=self.bus, HOME=str(home),
                   XDG_CONFIG_HOME=str(home / ".config"), XDG_CACHE_HOME=str(home / ".cache"),
                   XDG_DATA_HOME=str(home / ".local/share"), XDG_RUNTIME_DIR=str(runtime),
                   SONA_TEST_DIR=str(work), PATH=f"{home / 'bin'}:{os.environ['PATH']}")
        return env

    def config_folder(self, home):
        return home / ".config" / "sona"

    def install_standins(self, home):
        for source, target in [(STANDINS / "tools.py", home / "bin" / name) for name in TOOLS] + [
                (STANDINS / "agent.py", home / ".local/bin/opencode")]:
            target.parent.mkdir(parents=True, exist_ok=True)
            shutil.copyfile(source, target)
            target.chmod(0o755)

    def add_application(self, home, name, argument):
        """An application that runs `xdg-open ARGUMENT` when started, so the start is recorded."""
        entry = home / ".local/share/applications" / f"{name.lower().replace(' ', '-')}.desktop"
        entry.parent.mkdir(parents=True, exist_ok=True)
        entry.write_text(f"[Desktop Entry]\nType=Application\nName={name}\n"
                         f"Exec={home / 'bin/xdg-open'} {argument}\n")

    def clock(self, work, env):
        libraries = sorted(Path("/usr").glob("lib*/**/libfaketimeMT.so.1"))
        return Clock(work, env, str(libraries[0])) if libraries else None

    def tray(self, app):
        """Starts a system tray for `app`, before the app itself."""
        self.spawn([sys.executable, str(STANDINS / "tray.py")], env=app.env)
        wait.settle(1.0)

    def tray_menu(self, app):
        file = app.work / "tray.json"
        return wait.until(lambda: file.exists() and json.loads(file.read_text() or "null"), timeout=10)

    def tray_click(self, app, label):
        request = app.work / "tray-click.txt"
        request.write_text(label)
        wait.until(lambda: not request.exists())
        wait.settle(0.8)

    def start_at_login_entry(self, home):
        return home / ".config/autostart/io.github.fankrits.sona.desktop"

    # ---- The screen ----

    def region(self, left, top, width, height):
        """The pixels of a rectangle, as a list of (r, g, b) row by row."""
        data = self.server.screen().root.get_image(left, top, width, height, X.ZPixmap, 0xFFFFFFFF).data
        return [(data[i + 2], data[i + 1], data[i]) for i in range(0, len(data), 4)]

    def pixel(self, x, y):
        return self.region(x, y, 1, 1)[0]

    def shows_desktop(self, x, y):
        return all(abs(a - b) <= 2 for a, b in zip(self.pixel(x, y), BACKGROUND))

    def island_drawn(self):
        """The closed island is black at the top centre, in either shape."""
        return sum(self.pixel(self.width // 2, 16)) < 12

    def screenshot(self, path):
        rgb = bytes(channel for pixel in self.region(0, 0, self.width, self.height) for channel in pixel)
        png.write(path, self.width, self.height, rgb)

    # ---- Windows ----

    def _windows(self):
        pending = [self.server.screen().root]
        while pending:
            window = pending.pop()
            try:
                pending.extend(window.query_tree().children)
                yield window, window.get_wm_name(), window.get_attributes().map_state == X.IsViewable
            except XError:
                continue

    def windows(self, title):
        return [window for window, name, viewable in self._windows() if name == title and viewable]

    def window(self, title):
        """The (left, top, width, height) of the visible window named `title`, or None."""
        for window in self.windows(title):
            try:
                at = self.server.screen().root.translate_coords(window, 0, 0)
                size = window.get_geometry()
                return at.x, at.y, size.width, size.height
            except XError:
                continue
        return None

    def close_window(self, title):
        """Asks the window to close, as its close button does."""
        protocols, delete = self.server.intern_atom("WM_PROTOCOLS"), self.server.intern_atom("WM_DELETE_WINDOW")
        for window in self.windows(title):
            window.send_event(event.ClientMessage(window=window, client_type=protocols,
                                                  data=(32, [delete, X.CurrentTime, 0, 0, 0])),
                              event_mask=X.NoEventMask)
        self.server.flush()

    def catcher(self, rect):
        return Catcher(self.server, rect)

    def drag_window(self, app, files):
        """The drag-and-drop stand-in offering `files`, in place of the one before."""
        if self.dnd:
            self.dnd.process.terminate()
            self.dnd.process.wait()
        self.dnd = Dnd(self, app, files)
        return self.dnd

    # ---- The pointer and the keys ----

    def _xdotool(self, *args):
        subprocess.run(["xdotool", *args], env=self.x_env, check=True, stdout=subprocess.DEVNULL)

    def move(self, x, y):
        self._xdotool("mousemove", str(x), str(y))

    def click(self, x, y):
        self.move(x, y)
        wait.settle(0.1)
        self._xdotool("click", "1")

    def drag(self, start, *through):
        self.move(*start)
        self._xdotool("mousedown", "1")
        for x, y in [(start[0] + 16, start[1] - 8), *through]:
            wait.settle(0.2)
            self.move(x, y)
        wait.settle(0.5)
        self._xdotool("mouseup", "1")
        wait.settle(0.8)

    def key(self, keys):
        """Presses keys such as "ctrl+alt+space" or "Return"."""
        self._xdotool("key", keys)
        wait.settle(0.3)

    def type(self, text):
        self._xdotool("type", "--delay", "25", text)
        wait.settle(0.2)

    def swipe(self, forward):
        """A sideways two-finger swipe over whatever the pointer is on: X reports it as scrolling left
        (button 6) or right (7), and scrolling right goes forward, to the tab on the right."""
        for _ in range(6):
            self._xdotool("click", "7" if forward else "6")
        wait.settle(1.0)

    # ---- The clipboard ----

    def copy(self, data, kind=None, selection="clipboard"):
        command = ["xclip", "-selection", selection, "-i"] + (["-t", kind] if kind else [])
        subprocess.run(command, input=data.encode() if isinstance(data, str) else data, env=self.x_env,
                       check=True, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        wait.settle(1.0)  # the app notices a change in its own time

    def copy_files(self, paths):
        self.copy("".join(f"{Path(path).as_uri()}\r\n" for path in paths), "text/uri-list")

    def copy_password(self, text):
        self.spawn([sys.executable, str(STANDINS / "password.py"), text, "3"], env=self.x_env)
        time.sleep(3.5)

    def clipboard(self, kind="UTF8_STRING"):
        try:
            return subprocess.run(["xclip", "-selection", "clipboard", "-o", "-t", kind], env=self.x_env,
                                  capture_output=True, timeout=5).stdout
        except subprocess.TimeoutExpired:
            return b""
