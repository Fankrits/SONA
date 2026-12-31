"""Agent chat: messages and replies, approvals, the closed island's mark, and the chats it keeps."""
from harness import wait
from harness.chat import AMBER, EDIT, RUN, card_up, has_colour, send, shows_diff, transcript

NAME = "agent"

GREEN, RED = (61, 220, 132), (255, 92, 92)


def vivid(pixels):
    """How many pixels are clearly coloured, as highlighted code is."""
    return sum(max(pixel) - min(pixel) > 70 for pixel in pixels)


def recap(app, text):
    """What the agent was told of the chat so far, with the message `text`."""
    return next((line["recap"] for line in app.records("prompt") if line["text"] == text), "")


def run(t):
    chat(t)
    history(t)
    switched_off(t)


def chat(t):
    island, desk = t.island, t.desk
    app = t.app({"agent_approval": "ask"})
    mark = lambda: island.region(46, 6, 86, 26)  # the closed island's right side
    blank = island.still(46, 6, 86, 26)

    t.check("the agent tab starts the agent", island.tab("agent") and wait.until(lambda: app.records("session")))
    empty = island.still(-195, 80, 195, 375)
    send(t, "hello there")
    t.check("a message reaches the agent", app.prompted("hello there"))
    t.check("and the reply is shown", wait.until(lambda: transcript(t) != empty))
    wait.settle(0.5)
    desk.key("ctrl+shift+c")
    t.check("Ctrl+Shift+C copies the last reply",
            wait.until(lambda: desk.clipboard() == b"You said: **hello there**"), desk.clipboard())
    plain = vivid(transcript(t))
    send(t, "code please")
    t.check("code in a reply is highlighted", wait.until(lambda: vivid(transcript(t)) > plain + 30))

    island.click("agent-input")
    desk.type("two")
    desk.key("shift+Return")
    desk.type("lines")
    desk.key("Return")
    t.check("Shift+Enter adds a line to the message", app.prompted("two\nlines"))

    island.click("agent-input")
    desk.type("/rev")
    desk.key("Return")
    desk.key("Return")
    t.check("/ offers the agent's commands", app.prompted("/review"), [text for text, _ in app.prompts()])

    send(t, EDIT)
    t.check("an edit waits to be approved", card_up(t) and not app.tools_used(), app.tools_used())
    t.check("and the card shows the change as a diff", shows_diff(t))
    island.close()
    t.check("the closed island's mark turns amber meanwhile", wait.until(lambda: has_colour(mark(), AMBER)))
    island.open()
    island.click("agent-input")
    desk.key("ctrl+Return")
    t.check("Ctrl+Enter allows it once", wait.until(lambda: app.tools_used() == [("edit", True, True)]),
            app.tools_used())
    wait.settle(0.5)
    send(t, RUN)
    card_up(t)
    island.click("agent-reject")
    t.check("Deny refuses it", wait.until(lambda: app.tools_used()[1:] == [("run", True, False)]), app.tools_used())
    wait.settle(1.0)
    desk.type("and go on")  # without clicking the message first
    desk.key("Return")
    t.check("and what is typed next is a message again", app.prompted("and go on"), [p for p, _ in app.prompts()])

    wait.settle(3.0)  # the green mark of the finished turn fades
    send(t, "wait for the mark")
    wait.settle(0.5)
    island.close()
    t.check("while the agent works its mark is on the closed island", wait.until(lambda: mark() != blank))
    (app.work / "release").write_text("done")
    t.check("green when the work is done", wait.until(lambda: has_colour(mark(), GREEN), timeout=4))
    island.open()
    send(t, "wait and fail")
    wait.settle(0.5)
    island.close()
    (app.work / "release").write_text("fail")
    t.check("red when it fails", wait.until(lambda: has_colour(mark(), RED), timeout=4))

    island.open()
    send(t, "wait to be stopped")
    app.prompted("wait to be stopped")
    wait.settle(0.5)
    island.click("agent-send")
    cancelled = lambda: len(app.records("cancel"))
    t.check("the stop button cancels the turn", wait.until(cancelled))
    wait.settle(0.5)
    send(t, "wait to be escaped")
    app.prompted("wait to be escaped")
    wait.settle(0.5)
    desk.key("Escape")
    t.check("and so does Escape", wait.until(lambda: cancelled() == 2), cancelled())


def history(t):
    island, desk = t.island, t.desk
    app = t.app()
    saved = lambda: (app.saved("agent_history.json") or {}).get("conversations", [])
    titles = lambda: [conversation.get("title") for conversation in saved()]
    listed = lambda: island.still(-195, 80, 195, 375)

    island.tab("agent")
    send(t, "first chat")
    app.prompted("first chat")
    wait.settle(0.5)
    sessions = len(app.records("session"))
    island.click("agent-new")
    send(t, "second chat")
    t.check("New chat starts a new session", app.prompted("second chat") and len(app.records("session")) > sessions)
    wait.settle(0.5)
    desk.key("ctrl+n")
    send(t, "third chat")
    t.check("and so does Ctrl+N", app.prompted("third chat") and wait.until(
        lambda: titles() == ["third chat", "second chat", "first chat"]), titles())

    on_screen = listed()
    island.click("agent-history")
    everything = listed()
    island.click("agent-history-search")
    desk.type("first")
    t.check("saved chats are searched", listed() != everything)
    desk.key("Escape")  # clears the search
    desk.key("Escape")  # closes the list
    t.check("Escape closes the list", listed() == on_screen and island.is_open())

    island.click("agent-history")
    island.click("agent-history-2")
    send(t, "carry on")
    app.prompted("carry on")
    t.check("a saved chat is opened again, and goes on where it left off",
            "User: second chat" in recap(app, "carry on"), recap(app, "carry on"))

    wait.settle(0.5)
    island.click("agent-history")
    island.click("agent-history-delete-1")  # the one just carried on, at the top
    t.check("a saved chat can be deleted", wait.until(lambda: titles() == ["third chat", "first chat"]), titles())
    island.click("agent-history-clear")
    wait.settle(1.0)
    kept = titles()
    island.click("agent-history-clear")
    t.check("Clear takes a second click", kept == ["third chat", "first chat"] and wait.until(lambda: saved() == []),
            (kept, titles()))

    send(t, "kept after quitting")
    wait.until(lambda: titles() == ["kept after quitting"])
    app.restart()
    island.tab("agent")
    send(t, "after the restart")
    app.prompted("after the restart")
    t.check("chats are kept after a restart", "User: kept after quitting" in recap(app, "after the restart"),
            recap(app, "after the restart"))
    t.change("Agent", "history-clear", "history-clear")
    t.check("Settings can clear them too", wait.until(lambda: saved() == []), titles())
    t.change("Agent", "history-keep")
    island.tab("agent")
    send(t, "not to be kept")
    app.prompted("not to be kept")
    wait.settle(1.5)
    app.restart()
    island.tab("agent")
    send(t, "what was said")
    app.prompted("what was said")
    t.check("and can be told not to keep them after a restart", app.setting("agent_keep_history") is False
            and saved() == [] and recap(app, "what was said") == "", (titles(), recap(app, "what was said")))


def switched_off(t):
    island, desk = t.island, t.desk
    app = t.app()
    island.open()
    tabs = island.tab_count()
    t.change("Agent", "agent-show")
    t.check("the Agent tab can be turned off", wait.until(lambda: app.setting("agent") is False)
            and island.open() and island.tab_count() == tabs - 1, (app.setting("agent"), island.tab_count()))
    island.close()
    desk.key("alt+j")
    wait.settle(1.0)
    t.check("and then Alt+J does nothing", not island.is_open())
