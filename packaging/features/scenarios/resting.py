"""Resting: while nobody uses the island its window closes, which frees what the GPU held, and a
copy of the closed island stands in until the island is wanted or what it shows changes. Only X11
has the copy."""
from harness import png, wait
from harness.chat import has_colour, send
from harness.music import RED, is_colour, track

NAME = "resting"
GREEN = (16, 200, 64)
DONE = (61, 220, 132)  # the agent mark once a turn is over
BARS = (60, 5, 96, 27)  # the closed equalizer
MARK = (46, 6, 86, 26)  # the closed agent mark
MINUTES = (57, 6, 72, 27)  # "4:" of the closed countdown
SECONDS = (73, 6, 88, 27)


def run(t):
    if not t.desk.rests:
        t.skip("the island resting", "only X11 has a stand-in for its window")
        return
    pointer(t)
    reached(t)
    music(t)
    countdown(t)
    agent(t)
    behind_settings(t)
    tray(t)


def rests(t):
    """Whether the island's window closes, which it does after a quiet spell."""
    return wait.until(lambda: not t.desk.windows("SONA"), timeout=15)


def pointer(t):
    """The stand-in itself, and coming back to the island with the pointer."""
    island, desk = t.island, t.desk
    t.app()
    island.rest()
    t.check("with nothing to show, the island's window closes", rests(t))
    t.check("and a copy of the closed island stays", sum(desk.pixel(island.centre, 16)) < 12
            and desk.shows_desktop(island.centre - 300, 4))
    beside = desk.catcher((island.centre + 120, 4, 60, 24))
    desk.click(island.centre + 150, 16)
    t.check("which leaves clicks beside it to the window underneath", wait.until(beside.clicks))
    t.check("the pointer on the copy opens the island", island.open())
    island.rest()  # a jump away: the window that came back never saw the pointer move over it
    t.check("and moving away closes it", wait.until(lambda: not island.is_open()))
    t.check("after which it rests again", rests(t))


def reached(t):
    """The other ways back: a dragged file, a shortcut and a second launch."""
    island, desk = t.island, t.desk
    app = t.app()
    one = app.work / f"one{desk.document_suffix}"
    one.write_text("one")

    rested = rests(t)
    dnd = desk.drag_window(app, [one])
    desk.drag(dnd.source, (island.centre, 12), (island.centre, 100))
    t.check("a file dragged onto the copy is kept on the shelf",
            rested and wait.until(lambda: app.shelf() == [str(one)]), app.shelf())
    island.close()
    held_over_rest(t, app, one)

    rested = rests(t)
    desk.key("ctrl+alt+space")
    t.check("the search shortcut brings it back", rested and wait.until(lambda: island.shows_tab("search")))
    empty = island.still(-190, 108, 190, 134)
    desk.type("6*7")
    t.check("ready to type in", wait.until(lambda: island.region(-190, 108, 190, 134) != empty))
    island.close()

    rested = rests(t)
    again = app.launch_again("--search")
    t.check("so does a second launch",
            rested and again.returncode == 0 and wait.until(lambda: island.shows_tab("search")))


def held_over_rest(t, app, first):
    """A drag that is already under way as the island goes to rest."""
    island, desk = t.island, t.desk
    two = app.work / f"two{desk.document_suffix}"
    two.write_text("two")
    dnd = desk.drag_window(app, [two])
    desk.move(*dnd.source)
    desk.button(True)
    desk.move(dnd.source[0] + 16, dnd.source[1] - 8)
    rested = rests(t)
    for y in (12, 100):
        for x in (island.centre + 1, island.centre):
            desk.move(x, y)
            wait.settle(0.2)
    desk.button(False)
    t.check("and one held since before the island rested",
            rested and wait.until(lambda: sorted(app.shelf()) == sorted([str(first), str(two)])), app.shelf())
    island.close()


def music(t):
    island, desk = t.island, t.desk
    app = t.app()
    cover = png.solid(app.work / "local.png", RED).as_uri()
    rested = rests(t)
    app.give("player.json", track(cover))
    t.check("a track that starts playing brings it back, with its cover",
            rested and wait.until(lambda: is_colour(island.pixel("closed-art"), RED)), island.pixel("closed-art"))

    rested = rests(t)
    bars = island.region(*BARS)
    t.check("while it plays the island rests too, showing the cover and moving the equalizer",
            rested and is_colour(island.pixel("closed-art"), RED)
            and wait.until(lambda: island.region(*BARS) != bars))

    other = png.solid(app.work / "next.png", GREEN).as_uri()
    app.give("player.json", track(other, title="Next"))
    t.check("another track brings it back, with that one's cover",
            wait.until(lambda: is_colour(island.pixel("closed-art"), GREEN)), island.pixel("closed-art"))

    app.give("player.json", track(other, title="Next", status="paused"))
    wait.settle(1.5)
    shown = island.region(-106, 0, 106, 32)
    rested = rests(t)
    wait.settle(0.5)
    t.check("a paused track rests as it was drawn", rested and island.region(-106, 0, 106, 32) == shown)
    desk.move(island.centre, 12)
    t.check("and the pointer on the copy opens it", wait.until(island.is_open))
    island.close()


def alike(a, b):
    """The same picture, give or take a renderer's rounding."""
    return all(abs(x - y) <= 2 for p, q in zip(a, b) for x, y in zip(p, q))


def countdown(t):
    """A countdown rests, running or not: the copy writes the seconds of a running one."""
    island = t.island
    t.app()
    island.tab("timer")
    island.click("timer-start")
    island.close()
    wait.settle(2.0)
    minutes = island.region(*MINUTES)
    rested = rests(t)
    seconds = island.region(*SECONDS)
    t.check("a running countdown rests too, counting on",
            rested and wait.until(lambda: island.region(*SECONDS) != seconds, timeout=3))
    t.check("written as the window wrote it",
            any(min(pixel) > 128 for pixel in minutes) and alike(island.region(*MINUTES), minutes))
    island.tab("timer")
    island.click("timer-pause")
    island.close()
    wait.settle(1.0)
    shown = island.region(-106, 0, 106, 32)
    t.check("a paused one rests with its figure", rests(t) and island.region(-106, 0, 106, 32) == shown)


def agent(t):
    """A working agent's mark goes on moving on the copy, and the window comes back when it goes."""
    island = t.island
    app = t.app()
    mark = lambda: island.region(*MARK)
    blank = island.still(*MARK)
    island.tab("agent")
    wait.until(lambda: app.records("session"))
    send(t, "wait for the mark")
    app.prompted("wait for the mark")
    wait.settle(0.5)
    island.close()
    rested = rests(t)
    first = mark()
    t.check("while the agent works the island rests too, moving its mark",
            rested and first != blank and wait.until(lambda: mark() != first))
    (app.work / "release").write_text("done")
    t.check("which turns green when the work is done", wait.until(lambda: has_colour(mark(), DONE), timeout=4))
    t.check("and the window comes back once it goes",
            wait.until(lambda: t.desk.windows("SONA"), timeout=8) and wait.until(lambda: mark() == blank))


def behind_settings(t):
    """Settings is a window of its own: the island rests behind it, and still follows it."""
    island, desk = t.island, t.desk
    app = t.app()
    t.settings("Search")
    t.check("with Settings open the island rests too", rests(t) and t.window.shown())
    app.give("player.json", track(png.solid(app.work / "behind.png", RED).as_uri()))
    wait.until(lambda: is_colour(island.pixel("closed-art"), RED))
    rested = rests(t)
    bars = island.region(*BARS)
    t.check("and a playing track's equalizer still moves on it",
            rested and wait.until(lambda: island.region(*BARS) != bars))
    shortcuts_behind_settings(t, app)

    t.window.click("Appearance")
    # A pill floats below the top edge of the screen, which a notch covers.
    floats = lambda: desk.shows_desktop(island.centre, 2) and sum(desk.pixel(island.centre, 24)) < 12
    rested = rests(t)
    t.window.click("appearance-pill")
    t.check("a change made there shows on it", rested and wait.until(floats), app.setting("shape"))
    t.check("and it rests again with it", rests(t) and floats())
    t.check("where the pointer still opens it", island.open() and t.window.shown())
    island.close()
    rested = rests(t)
    t.window.close()
    wait.settle(1.0)
    t.check("and closing Settings leaves it resting", rested and not desk.windows("SONA") and island.open())


def shortcuts_behind_settings(t, app):
    """Shortcuts belong to the app, not to the island's window: changed while it rests, they hold."""
    island, desk = t.island, t.desk
    rested = rests(t)
    t.window.click("search-shortcut")
    desk.key("ctrl+alt+k")
    recorded = wait.until(lambda: app.setting("search_shortcut") == "option-cmd-k")
    wait.settle(0.5)
    desk.key("ctrl+alt+k")
    t.check("a shortcut recorded there is held while the island rests",
            rested and recorded and wait.until(lambda: island.shows_tab("search")))
    island.close()
    rested = rests(t)
    t.window.click("search-shortcut")
    wait.settle(0.5)
    desk.key("ctrl+alt+k")
    wait.settle(1.0)
    t.check("and let go of while another is recorded", rested and not island.is_open())


def tray(t):
    """The tray's menu, while there is no window at all."""
    app = t.app(tray=True)
    rested = rests(t)
    t.desk.tray_click(app, "Settings…")
    t.check("the tray opens Settings while it rests", rested and t.window.wait())
    t.window.close()
    rested = rests(t)
    t.desk.tray_click(app, "Quit SONA")
    t.check("and quits it", rested and wait.until(lambda: not app.running()))
