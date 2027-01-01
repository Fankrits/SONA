"""Reaching the running island from outside: global shortcuts, the command line and the tray."""
from harness import wait

NAME = "system"

MENU = ("Agent Chat", "Send Clipboard to Agent", "Search", "Show File Shelf", "Add Files…",
        "Clear Shelf", "Settings…", "About SONA", "Quit SONA")


def run(t):
    island, desk, window = t.island, t.desk, t.window
    app = t.app(tray=True)

    def shows(tab):
        return wait.until(lambda: island.shows_tab(tab))

    for flag, tab in (("--search", "search"), ("--agent", "agent"), ("--clipboard", "clipboard")):
        island.close()
        app.launch_again(flag)
        t.check(f"sona {flag} opens the {tab} tab", shows(tab))
    island.close()
    app.launch_again("--settings")
    t.check("sona --settings opens Settings", window.wait())
    window.close()

    island.close()
    desk.key("alt+j")
    t.check("Alt+J opens the agent from anywhere", shows("agent"))
    desk.key("alt+j")
    t.check("and closes it", wait.until(lambda: not island.is_open()))
    desk.copy("send this along")
    desk.key("alt+shift+j")
    t.check("Alt+Shift+J sends what was copied to the agent", app.prompted("send this along"))
    wait.settle(1.0)
    desk.copy("and this too")
    app.launch_again("--send-agent")
    t.check("sona --send-agent does too", app.prompted("and this too"))
    island.close()

    menu = desk.tray_menu(app)
    if menu is None:
        t.skip("the tray icon offers the menu", "Wine does not let another program read a menu")
    else:
        t.check("the tray icon offers the menu", menu and set(MENU) <= set(menu), menu)
    desk.tray_click(app, "Search")
    t.check("tray: Search", shows("search"))
    island.close()
    desk.tray_click(app, "Agent Chat")
    t.check("tray: Agent Chat", shows("agent"))
    island.close()
    note = app.work / "note.txt"
    note.write_text("note")
    with desk.picking(app, [note]):
        desk.tray_click(app, "Add Files…")
    t.check("tray: Add Files", wait.until(lambda: app.shelf() == [str(note)]), app.shelf())
    island.close()
    desk.tray_click(app, "Show File Shelf")
    t.check("tray: Show File Shelf", shows("shelf"))
    island.close()
    desk.tray_click(app, "Clear Shelf")
    t.check("tray: Clear Shelf", wait.until(lambda: app.shelf() == []), app.shelf())
    for entry in ("Settings…", "About SONA"):
        desk.tray_click(app, entry)
        t.check(f"tray: {entry}", window.wait())
        window.close()
    desk.tray_click(app, "Quit SONA")
    t.check("tray: Quit SONA", wait.until(lambda: not app.running()))

    draft = t.app({"agent_send_source": "clipboard-draft"})
    desk.copy("only a draft")
    desk.key("alt+shift+j")
    shows("agent")
    wait.settle(1.5)
    sent = any(text == "only a draft" for text, _ in draft.prompts())
    desk.key("Return")
    t.check("Send to Agent can fill a draft to send yourself", not sent and draft.prompted("only a draft"))

    selection = t.app({"agent_send_source": "selection-send"})
    desk.select("the selected words")
    desk.key("alt+shift+j")
    t.check("or send the selected text", selection.prompted("the selected words"))
    selection.launch_again("--quit")
    t.check("sona --quit ends it", wait.until(lambda: not selection.running()))
