"""What the Linux and Windows desktops of the feature test share: the programs they start, what is
on the screen, and the pointer's gestures. Each system implements region, move, button, window,
run_standin and the rest it is asked for."""
import subprocess

from . import png, wait

BACKGROUND = (0x2F, 0x4F, 0x6F)
# The names the stand-in agent is installed under: every agent SONA offers by itself, one from its
# list of others, and one of the user's own.
AGENTS = ("opencode", "agy", "claude", "codex", "cursor-agent", "gemini", "my-agent")


class DragWindow:
    """The drag-and-drop stand-in's window: files are dragged from its left half, and dropped onto
    its right half, which writes their addresses to `received`."""

    def __init__(self, desk, app, script, files):
        self.received = app.work / "received.txt"
        self.received.unlink(missing_ok=True)
        self.process = desk.run_standin(script, self.received, *files)
        left, top, width, height = wait.until(lambda: desk.window("feature-dnd"), timeout=15)
        self.source = (left + width // 4, top + height // 2)
        self.target = (left + 3 * width // 4, top + height // 2)


class Desktop:
    width, height = 1280, 800
    dnd_script = None  # the system's drag-and-drop stand-in
    drags_out = True  # whether a file can be dragged out of SONA here
    see_through = True  # whether the desktop shows round the island's corners and under its shadow
    rests = False  # whether SONA closes the island's window while it shows nothing
    watches_players = False  # whether SONA runs its media helper only while a player is there

    def __init__(self):
        self.processes = []  # for the whole run
        self.helpers = []  # for one scenario
        self.dnd = None

    def closed_by_itself(self, island):
        """Whether the island, just opened or switched, has closed under the pointer. Only Wine
        does that (see the Windows adapter)."""
        return False

    # ---- The programs ----

    def show_player(self, app):
        """Puts the stand-in player where SONA looks for players."""

    def drop_player(self):
        """Takes it away again, as when a player is quit."""

    def started_by(self, app):
        """The command lines of the processes SONA has running, or None where that is not looked at."""
        return None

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

    def drag_window(self, app, files):
        """The drag-and-drop stand-in offering `files`, in place of the one before."""
        if self.dnd:
            self.dnd.process.terminate()
            self.dnd.process.wait()
        self.dnd = DragWindow(self, app, self.dnd_script, files)
        return self.dnd

    # ---- The screen ----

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

    def check_media_helper(self, t, app):
        """Checks the media helper against the system's own tools, where the test has to do that
        separately: on Linux it runs whole, calling the stand-in playerctl."""

    # ---- The pointer ----

    def click(self, x, y):
        self.move(x, y)
        wait.settle(0.1)
        self.button(True)
        self.button(False)

    def drag(self, start, *through):
        self.move(*start)
        self.button(True)
        for x, y in [(start[0] + 16, start[1] - 8), *through]:
            wait.settle(0.2)
            self.move(x, y)
            for dx in (1, 0):  # a hand is never quite still, and a drag may be followed move by move
                wait.settle(0.1)
                self.move(x + dx, y)
        wait.settle(0.5)
        self.button(False)
        wait.settle(0.8)
