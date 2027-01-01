"""What a person does with the island and the Settings window. The controls are found by position,
measured at 100% scaling: the island's from the top centre of the screen, and the window's from its
top left, with the page scrolled to its start unless the position says otherwise. A change to a
view's layout is followed here and nowhere else."""
import sys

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
    "agent-history-clear": (165, 96), "agent-history-1": (-165, 159), "agent-history-2": (-165, 195),
    "agent-history-delete-1": (175, 159), "agent-reject": (-58, 345), "agent-model": (144, 404),
    # The model button's list: the agents along its top, while the first is chosen, then the models.
    "picker-antigravity": (-82, 99), "picker-claude": (-49, 99), "picker-codex": (-16, 99),
    "picker-cursor": (17, 99), "picker-setup": (161, 99), "model-2": (-167, 179),
    # The attached files above the composer, or above Search's results.
    "chip-picture": (-182, 356), "chip-remove": (-171, 344), "search-chip-remove": (-84, 108),
    "search-result-1": (-100, 121), "search-result-2": (-100, 163),
    "shelf-empty": (0, 113), "shelf-item-1": (-157, 85), "shelf-item-2": (-75, 85), "shelf-remove-1": (-129, 65),
    "shelf-add": (66, 156), "shelf-clear": (151, 156),
    "clipboard-row-1": (-120, 60), "clipboard-row-2": (-120, 104), "clipboard-pin-1": (164, 60),
    "clipboard-remove-1": (190, 60), "clipboard-clear": (160, 388),
}

# Where the Settings page must be for a control to be at its position: scrolled to its start, to its
# end, or to its end in a window 760 high, which shows what neither view of the usual one does.
TOP, END, TALL = "top", "end", "tall"
HEIGHTS = {TOP: 520, END: 520, TALL: 760}
SIDEBAR = 200  # the list of pages; what is right of it scrolls

SETTINGS = {
    "General": (99, 35), "Appearance": (99, 67), "Media": (99, 99), "Timer": (99, 131), "Search": (99, 163),
    "Agent": (99, 195), "Clipboard": (99, 227), "Shelf": (99, 259), "About": (99, 291),
    "general-login": (654, 82), "general-tray": (654, 144), "general-folder": (632, 206),
    "general-reset": (656, 248), "general-quit": (660, 290),
    "appearance-notch": (560, 226), "appearance-pill": (638, 226),
    "hover-instant": (497, 268), "hover-short": (569, 268), "hover-long": (641, 268),
    "accent-album": (546, 357), "accent-custom": (633, 357), "accent-green": (585, 399),
    "accent-hue": (592, 441), "accent-strength": (660, 483),  # on their sliders: blue, and nearly full
    # The background's choices, while its tint slider shows below them: not while Black is chosen.
    "background-black": (497, 42, END), "background-tinted": (569, 42, END), "background-fade": (641, 42, END),
    "tint-most": (462, 79, END), "indicator-music": (508, 163, END), "indicator-own": (620, 163, END),
    "corners-sharp": (497, 267, END), "corners-regular": (569, 267, END), "corners-round": (641, 267, END),
    "animation-standard": (427, 309, END), "animation-calm": (498, 309, END),
    "animation-snappy": (569, 309, END), "animation-bouncy": (642, 309, END),
    "accent-controls": (654, 371, END), "appearance-shadow": (654, 413, END), "appearance-reset": (621, 475, END),
    # Windows also follows Apple Music, between the other two, so its control is wider.
    "media-show": (654, 82), "source-auto": (447 if sys.platform == "win32" else 530, 124),
    "source-apple": (540, 124), "source-spotify": (629, 124),
    "cover-rounded": (497, 213), "cover-square": (569, 213), "cover-circle": (641, 213),
    "closed-art-show": (654, 255), "closed-equalizer-show": (654, 297), "equalizer-animate": (654, 339),
    "timer-show": (654, 82), "timer-open-when-done": (654, 144), "timer-sound": (654, 186),
    "search-show": (654, 81), "search-shortcut": (614, 123), "search-shortcut-reset": (525, 123),
    "search-apps": (654, 213), "search-files": (654, 255), "search-web": (654, 297),
    "engine-google": (427, 359), "engine-duckduckgo": (498, 359), "engine-brave": (570, 359),
    "engine-perplexity": (641, 359), "results-fewer": (580, 421), "results-more": (668, 421),
    "search-icons": (654, 463), "search-subtitles": (654, 505),
    "agent-show": (654, 82), "agent-in-search": (654, 124), "agent-add": (280, 300),
    "catalog-gemini": (461, 336), "agent-command": (461, 178, TALL), "agent-connect": (648, 250, TALL),
    "agent-shortcut": (614, 72, END), "agent-shortcut-reset": (518, 72, END),
    "send-shortcut": (614, 114, END), "send-shortcut-reset": (518, 114, END), "send-draft": (545, 156, END),
    "send-clip": (455, 156, END), "send-selection": (635, 156, END),
    "permissions-ask": (289, 281, END), "permissions-edit": (376, 281, END),
    "permissions-read": (462, 281, END), "permissions-all": (548, 281, END),
    "history-keep": (654, 364, END), "history-clear": (636, 406, END),
    "clipboard-history": (654, 81), "clipboard-shortcut": (615, 124), "clipboard-shortcut-reset": (525, 124),
    "clipboard-clear-recent": (637, 213),
    "shelf-show": (654, 82), "shelf-keep": (654, 124), "shelf-take-off": (654, 166),
    "shelf-add-files": (588, 228), "shelf-clear-all": (657, 228),
    "about-update": (614, 129), "about-auto": (654, 171), "about-website": (649, 233),
}


def lit(pixels):
    """How many pixels are bright, as text and icons are."""
    return sum(sum(pixel) > 240 for pixel in pixels)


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
        return self._to_stay(self._hover)

    def _hover(self):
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
        def switch():
            if not self.is_open():
                self._hover()
            self.click(f"tab-{name}")

        if name == "settings":
            switch()  # the gear opens a window instead, and the island closes
        else:
            self._to_stay(switch)
        return wait.until(lambda: self.shows_tab(name))

    def _to_stay(self, act):
        """Does `act`, which leaves the island open, again if the island then closes by itself."""
        for _ in range(2):
            result = act()
            if not self.desk.closed_by_itself(self):
                return result
            self.rest()  # it opens again only once the pointer comes back
            wait.settle(0.3)
        return act()

    def tab_count(self):
        """How many tabs the open island's header shows."""
        slots = [dx for name, (dx, _) in ISLAND.items() if name.startswith("tab-")]
        return sum(lit(self.region(dx - 9, 14, dx + 9, 32)) > 0 for dx in slots)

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

    def shows_page(self, page):
        """Whether the list of pages marks `page` as the one shown."""
        left, top, _, _ = self.shown()
        other = "About" if page != "About" else "General"
        marked, plain = (self.desk.pixel(left + 14, top + SETTINGS[name][1]) for name in (page, other))
        return sum(marked) - sum(plain) > 20

    def wait(self):
        found = wait.until(self.shown)
        wait.settle(0.8)
        return found

    def point(self, name):
        """Brings the control `name` into view, and returns where on the screen it is."""
        dx, dy, *view = SETTINGS[name]
        if dx > SIDEBAR:
            self._view(view[0] if view else TOP)
        left, top, _, _ = self.shown()
        return left + dx, top + dy

    def _view(self, view):
        left, top, width, height = self.shown()
        if height != HEIGHTS[view]:
            self.desk.resize_window(self.TITLE, HEIGHTS[view])
            wait.until(lambda: self.shown()[3] == HEIGHTS[view])
            wait.settle(0.8)
            left, top, width, height = self.shown()
        self.desk.scroll(left + width - 8, top + height // 2, down=view != TOP)

    def click(self, name):
        self.desk.click(*self.point(name))
        wait.settle(0.6)

    def close(self):
        found = self.shown()
        if not found:
            return
        left, top, _, height = found
        spot = left + 14, top + height - 14  # at the foot of the list of pages
        before = self.desk.pixel(*spot)
        self.desk.close_window(self.TITLE)
        wait.until(lambda: not self.shown())
        wait.until(lambda: self.desk.pixel(*spot) != before)  # Wine shows a closed window for a while
