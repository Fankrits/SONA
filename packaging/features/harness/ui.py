"""What a person does with the island and the Settings window. The controls are found by position,
measured at 100% scaling: the island's from the top centre of the screen, and the window's from its
top left. A change to a view's layout is followed here and nowhere else."""
from . import wait

ISLAND = {
    "tab-music": (-187, 23), "tab-shelf": (-153, 23), "tab-timer": (-119, 23), "tab-clipboard": (-85, 23),
    "tab-agent": (119, 23), "tab-search": (153, 23), "tab-settings": (187, 23),
    "closed-art": (-79, 15), "closed-mark": (66, 15),
    "music-art": (-152, 110), "music-previous": (8, 142), "music-play": (57, 142), "music-next": (107, 142),
    "music-seek-start": (-44, 112), "music-seek-end": (159, 112),
    "timer-minus": (-138, 90), "timer-plus": (138, 90), "timer-5m": (-176, 159), "timer-10m": (-116, 159),
    "timer-30m": (-52, 159), "timer-1hr": (9, 159), "timer-start": (161, 159), "timer-reset": (-150, 158),
    "timer-pause": (166, 158), "timer-dismiss": (-1, 142),
    "agent-paperclip": (-182, 404), "agent-input": (-60, 404), "agent-send": (181, 404),
    "agent-new": (159, 56), "agent-history": (189, 56), "agent-history-search": (-100, 125),
    "shelf-empty": (0, 113), "shelf-item-1": (-157, 85), "shelf-item-2": (-75, 85), "shelf-remove-1": (-129, 65),
    "shelf-add": (66, 156), "shelf-clear": (151, 156),
    "clipboard-row-1": (-120, 60), "clipboard-row-2": (-120, 104), "clipboard-pin-1": (164, 60),
    "clipboard-clear": (160, 388),
}

SETTINGS = {
    "General": (99, 35), "Appearance": (99, 67), "Media": (99, 99), "Timer": (99, 131), "Search": (99, 163),
    "Agent": (99, 195), "Clipboard": (99, 227), "Shelf": (99, 259), "About": (99, 291),
    "general-login": (654, 82), "general-folder": (632, 206), "general-reset": (656, 248),
    "appearance-notch": (560, 226), "appearance-pill": (638, 226),
    "search-show": (654, 81), "search-shortcut": (614, 123), "clipboard-history": (654, 81),
    "about-update": (614, 129),
}


class Island:
    def __init__(self, desk):
        self.desk = desk
        self.centre = desk.width // 2

    def point(self, name):
        dx, dy = ISLAND[name]
        return self.centre + dx, dy

    def click(self, name):
        self.desk.click(*self.point(name))
        wait.settle(0.4)

    def pixel(self, name):
        return self.desk.pixel(*self.point(name))

    def is_open(self):
        return not self.desk.shows_desktop(self.centre, 100)

    def rest(self):
        """Moves the pointer far from the island."""
        self.desk.move(self.centre, self.desk.height - 40)

    def open(self):
        self.desk.move(self.centre, 12)
        opened = wait.until(self.is_open)
        wait.settle(0.6)  # the spring
        return opened

    def close(self):
        if self.is_open():  # one opened by a shortcut closes only once the pointer has been over it
            self.desk.move(self.centre, 12)
            wait.settle(0.3)
        self.rest()
        closed = wait.until(lambda: not self.is_open())
        wait.settle(0.6)
        return closed

    def shows_tab(self, name):
        """Whether the tab's icon sits in the highlight that marks the chosen one."""
        if not self.is_open():
            return False
        x, y = self.point(f"tab-{name}")
        inside, outside = self.desk.pixel(x - 11, y), self.desk.pixel(x - 17, y)
        return sum(inside) - sum(outside) > 24

    def tab(self, name):
        if not self.is_open():
            self.open()
        self.click(f"tab-{name}")
        return wait.until(lambda: self.shows_tab(name))

    def region(self, left, top, right, bottom):
        """The pixels between two offsets from the top centre."""
        return self.desk.region(self.centre + left, top, right - left, bottom - top)

    def still(self, left, top, right, bottom):
        """The region once it has stopped changing, as a picture to compare later ones with."""
        picture = self.region(left, top, right, bottom)
        for _ in range(20):
            wait.settle(0.3)
            previous, picture = picture, self.region(left, top, right, bottom)
            if picture == previous:
                break
        return picture


class SettingsWindow:
    TITLE = "SONA Settings"

    def __init__(self, desk):
        self.desk = desk

    def shown(self):
        return self.desk.window(self.TITLE)

    def wait(self):
        found = wait.until(self.shown)
        wait.settle(0.8)
        return found

    def click(self, name):
        left, top, _, _ = self.shown()
        dx, dy = SETTINGS[name]
        self.desk.click(left + dx, top + dy)
        wait.settle(0.6)

    def close(self):
        self.desk.close_window(self.TITLE)
        wait.until(lambda: not self.shown())
