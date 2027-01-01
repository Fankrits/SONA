"""Clipboard history: text and pictures, copying again, pinning, passwords, and turning it off."""
from harness import png, wait
from harness.ui import lit

NAME = "clipboard"

SECOND_ROW = (-190, 80, 100, 108)  # a second entry's text, left of its buttons


def removing(t):
    """Unpinning, removing and clearing entries."""
    island, desk = t.island, t.desk
    app = t.app()
    holds = lambda text: wait.until(lambda: desk.clipboard() == text)
    saved = lambda: str(app.saved("clipboard.json"))
    for word in ("one", "two", "three"):
        desk.copy(word)
    island.tab("clipboard")
    island.click("clipboard-pin-1")
    pinned = wait.until(lambda: "three" in saved())
    island.click("clipboard-pin-1")
    t.check("a pinned entry can be unpinned", pinned and wait.until(lambda: "three" not in saved()), saved())
    island.click("clipboard-remove-1")
    island.click("clipboard-row-1")
    t.check("and any entry removed", holds(b"two"), desk.clipboard())
    island.click("clipboard-pin-1")
    wait.until(lambda: "two" in saved())
    before = lit(island.region(*SECOND_ROW))
    island.close()
    t.change("Clipboard", "clipboard-clear-recent")
    island.tab("clipboard")
    after = lit(island.region(*SECOND_ROW))
    island.click("clipboard-row-1")
    t.check("Settings clears what is not pinned", before and not after and holds(b"two"),
            (before, after, desk.clipboard()))


def run(t):
    island, desk = t.island, t.desk
    app = t.app()
    holds = lambda text: wait.until(lambda: desk.clipboard() == text)

    desk.copy("alpha")
    desk.copy("beta")
    desk.key("alt+v")
    t.check("Alt+V opens the clipboard", wait.until(lambda: island.shows_tab("clipboard")))
    island.click("clipboard-row-2")
    t.check("a click copies an older entry again", holds(b"alpha"), desk.clipboard())
    desk.key("alt+v")
    t.check("Alt+V closes it again", wait.until(lambda: not island.is_open()))

    picture = png.solid(app.work / "blue.png", (32, 96, 224), 80, 60)
    desk.copy(picture.read_bytes(), "image/png")
    desk.copy("gamma")
    island.tab("clipboard")
    island.click("clipboard-row-2")
    t.check("a copied picture is listed, and copied again",
            wait.until(lambda: png.size(desk.clipboard("image/png")) == (80, 60)))
    island.close()

    desk.copy("delta")
    desk.copy_password("hunter2")
    island.tab("clipboard")
    island.click("clipboard-row-1")
    t.check("what an app marks as a password is not listed", holds(b"delta"), desk.clipboard())

    island.click("clipboard-pin-1")
    saved = lambda: str(app.saved("clipboard.json"))
    t.check("a pinned entry is saved", wait.until(lambda: "delta" in saved()), saved())
    t.check("and nothing else is", not any(text in saved() for text in ("alpha", "beta", "gamma", "hunter2")), saved())
    island.close()
    app.restart()
    desk.copy("epsilon")
    island.tab("clipboard")
    island.click("clipboard-row-1")
    t.check("a pinned entry is still there after a restart", holds(b"delta"), desk.clipboard())

    island.close()
    desk.copy("zeta")
    desk.copy("eta")
    island.tab("clipboard")
    island.click("clipboard-clear")
    wait.settle(0.5)
    t.check("Clear leaves the island open, under the pointer", island.is_open())
    island.click("clipboard-row-2")
    wait.settle(1.0)
    left = desk.clipboard()
    island.click("clipboard-row-1")
    t.check("Clear keeps only what is pinned", left == b"eta" and holds(b"delta"), (left, desk.clipboard()))

    t.app({"clipboard": False})
    desk.copy("omega")
    desk.copy("psi")
    desk.key("alt+v")
    wait.settle(1.0)
    t.check("with the history off, Alt+V does nothing", not island.is_open())
    t.check("and there is no clipboard tab", not island.tab("clipboard"))
    island.tab("settings")
    t.window.wait()
    t.window.click("Clipboard")
    t.window.click("clipboard-history")  # on again: what was copied meanwhile must not be there
    t.window.close()
    island.close()
    t.check("turned on again, the tab is back", island.tab("clipboard"))
    island.click("clipboard-row-2")
    wait.settle(1.0)
    t.check("and nothing was recorded while it was off", desk.clipboard() == b"psi", desk.clipboard())
    removing(t)
