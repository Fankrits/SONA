"""File shelf: files dropped on the island, opened, dragged out, removed, picked and kept."""
from harness import png, wait

NAME = "shelf"

GREEN = (32, 192, 64)


def settings_page(t):
    """The choices on the Shelf page, made in the window."""
    island, desk = t.island, t.desk
    app = t.app()
    one = app.work / f"one{desk.document_suffix}"
    one.write_text("one")
    t.settings("Shelf")
    with desk.picking(app, [one]):
        t.window.click("shelf-add-files")
    t.check("Settings adds files to the shelf", wait.until(lambda: app.shelf() == [str(one)]), app.shelf())
    t.window.click("shelf-clear-all")
    t.check("and clears it", wait.until(lambda: app.shelf() == []), app.shelf())
    t.window.click("shelf-keep")
    t.window.click("shelf-take-off")
    chosen = lambda: (app.setting("keep_shelf"), app.setting("remove_dragged"))
    t.check("the shelf's choices are saved", wait.until(lambda: chosen() == (False, True)), chosen())
    t.window.close()

    # A fresh one: under Wine, the pointer can stay where it was once a file chooser has closed.
    app = t.app()
    island.open()
    tabs = island.tab_count()
    island.close()
    t.change("Shelf", "shelf-show")
    dnd = desk.drag_window(app, [one])
    desk.drag(dnd.source, (island.centre, 12), (island.centre, 100))
    wait.settle(2.0)
    island.open()
    t.check("the shelf can be taken off the island", app.setting("shelf") is False and island.tab_count() == tabs - 1
            and app.shelf() == [], (island.tab_count(), app.shelf()))


def run(t):
    settings_page(t)
    island, desk = t.island, t.desk
    app = t.app()
    one, two = app.work / f"one{desk.document_suffix}", app.work / "two.pdf"
    one.write_text("one")
    two.write_text("two")
    green = png.solid(app.work / "green.png", GREEN, 60, 60)
    thumbnail = lambda item: all(abs(a - b) <= 24 for a, b in zip(island.pixel(f"shelf-item-{item}"), GREEN))

    island.tab("shelf")
    empty = island.still(-195, 55, 195, 170)
    island.close()
    dnd = desk.drag_window(app, [one, green, two])
    desk.drag(dnd.source, (island.centre, 12), (island.centre, 100))
    kept = [str(one), str(green), str(two)]
    t.check("files dropped on the island are kept on the shelf", wait.until(lambda: app.shelf() == kept),
            app.shelf())
    island.tab("shelf")
    t.check("a picture shows its thumbnail", wait.until(lambda: thumbnail(2)), island.pixel("shelf-item-2"))
    island.click("shelf-item-1")
    t.check("a click opens the file", app.called("xdg-open", str(one)), app.calls("xdg-open"))

    island.tab("shelf")
    if desk.drags_out:
        desk.drag(island.point("shelf-item-1"), dnd.target)
        t.check("a file can be dragged out into another app",
                wait.until(lambda: dnd.received.exists() and one.as_uri() in dnd.received.read_text()))
        t.check("and stays on the shelf", app.shelf() == kept, app.shelf())
    else:
        t.skip("dragging files out of SONA", "Wine gives SONA's drag no drop source")
    island.close()
    island.tab("shelf")
    island.click("shelf-remove-1")
    t.check("a file can be removed", wait.until(lambda: app.shelf() == kept[1:]), app.shelf())
    island.click("shelf-clear")
    t.check("Clear empties the shelf", wait.until(lambda: app.shelf() == []), app.shelf())

    island.tab("shelf")
    with desk.picking(app, [one]):
        island.click("shelf-empty")
    t.check("an empty shelf opens the file chooser", wait.until(lambda: app.shelf() == [str(one)]), app.shelf())
    island.tab("shelf")
    with desk.picking(app, [green]):
        island.click("shelf-add")
    t.check("and Add picks more, newest first", wait.until(lambda: app.shelf() == [str(green), str(one)]), app.shelf())
    island.close()
    app.restart()
    island.tab("shelf")
    t.check("the shelf is kept after a restart", wait.until(lambda: thumbnail(1)), app.shelf())

    if desk.drags_out:
        taken = t.app({"remove_dragged": True})
        island.tab("shelf")
        with desk.picking(taken, [one]):
            island.click("shelf-empty")
        wait.until(lambda: taken.shelf())
        dnd = desk.drag_window(taken, [one])
        island.tab("shelf")
        desk.drag(island.point("shelf-item-1"), dnd.target)
        t.check("files can be set to leave the shelf once dragged out",
                wait.until(lambda: dnd.received.exists() and taken.shelf() == []), taken.shelf())

    forgetful = t.app({"keep_shelf": False})
    island.tab("shelf")
    with desk.picking(forgetful, [green]):
        island.click("shelf-empty")
    wait.settle(1.5)
    island.close()
    forgetful.restart()
    island.tab("shelf")
    t.check("or to be forgotten on restart", wait.until(lambda: island.region(-195, 55, 195, 170) == empty))
