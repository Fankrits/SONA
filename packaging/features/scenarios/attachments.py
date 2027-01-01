"""Chat attachments: files picked, pasted and dropped, the limit of ten, and attaching from search."""
from harness import png, wait

NAME = "attachments"


def files(folder, *names):
    paths = []
    for name in names:
        path = folder / name
        path.write_text(name)
        paths.append(path)
    return paths


def send(t, app, text):
    """Sends `text` from the chat, and returns the names of the files that went with it."""
    t.island.click("agent-input")
    t.desk.type(text)
    t.desk.key("Return")
    found = app.prompted(text)
    return found[0] if found else None


def run(t):
    island, desk = t.island, t.desk
    app = t.app()
    notes, plan = files(app.work, "notes.txt", "plan.pdf")
    island.tab("agent")

    with desk.picking(app, [notes, plan]) as chooser:
        island.click("agent-paperclip")
    t.check("the paperclip opens the file chooser", chooser.opened)
    wait.settle(1.0)
    names = send(t, app, "see the picked files")
    t.check("and what was picked goes with the message", names == ["notes.txt", "plan.pdf"], names)

    picture = png.solid(app.work / "picture.png", (32, 96, 224), 80, 60)
    desk.copy(picture.read_bytes(), "image/png")
    island.click("agent-input")
    desk.key("ctrl+v")
    names = send(t, app, "see the pasted picture")
    t.check("a copied picture is attached by pasting", names and len(names) == 1 and names[0].endswith(".png"),
            names)

    desk.copy_files([notes])
    island.click("agent-input")
    desk.key("ctrl+v")
    names = send(t, app, "see the pasted file")
    t.check("and so is a copied file", names == ["notes.txt"], names)

    dnd = desk.drag_window(app, [plan])
    island.tab("agent")
    desk.drag(dnd.source, (island.centre, 12), (island.centre - 80, 100))  # the chat's half of the drop zones
    island.tab("agent")
    names = send(t, app, "see the dropped file")
    t.check("a file dropped on the chat is attached", names == ["plan.pdf"], names)

    many = files(app.work, *(f"part-{i:02}.txt" for i in range(12)))
    with desk.picking(app, many):
        island.click("agent-paperclip")
    wait.settle(1.5)
    names = send(t, app, "see many files")
    t.check("a message takes ten files at most", names and len(names) == 10, names and len(names))

    island.tab("agent")
    picture_shown = lambda: all(abs(a - b) <= 24 for a, b in zip(island.pixel("chip-picture"), (32, 96, 224)))
    with desk.picking(app, [picture, notes]):
        island.click("agent-paperclip")
    t.check("an attached picture shows its thumbnail", wait.until(picture_shown), island.pixel("chip-picture"))
    island.click("chip-remove")
    names = send(t, app, "see what is left")
    t.check("and an attachment can be taken off again", names == ["notes.txt"], names)

    dnd = desk.drag_window(app, [plan])
    island.tab("search")
    desk.drag(dnd.source, (island.centre, 12), (island.centre - 80, 100))
    wait.until(lambda: island.shows_tab("search"))
    wait.settle(0.8)
    desk.type("about the drop")
    desk.key("Return")
    found = app.prompted("about the drop")
    t.check("a file dropped on search is attached, and Enter asks about it",
            found and found[0] == ["plan.pdf"], found)

    (app.home / "Documents").mkdir()
    files(app.home / "Documents", "budget-probe.txt")
    island.close()
    desk.key("ctrl+alt+space")
    wait.until(lambda: island.shows_tab("search"))
    desk.type("budget-probe")
    wait.settle(1.5)
    desk.key("ctrl+shift+a")
    desk.type("what is in it")
    desk.key("Return")
    found = app.prompted("what is in it")
    t.check("in search, Ctrl+Shift+A attaches the highlighted file for the agent",
            found and found[0] == ["budget-probe.txt"], [name for _, name in app.prompts()][-1:])

    island.close()
    desk.key("ctrl+alt+space")
    wait.until(lambda: island.shows_tab("search"))
    desk.key("ctrl+a")
    desk.type("budget-probe")
    wait.settle(1.5)
    desk.key("ctrl+shift+a")
    wait.settle(0.5)
    island.click("search-chip-remove")
    desk.type("? nothing attached")  # without clicking the search first
    desk.key("Return")
    found = app.prompted("nothing attached")
    t.check("and taken off again, leaving the search ready for typing", found and found[0] == [], found)
