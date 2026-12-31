"""Agent chat: talking to an agent, approving what it does, and what the closed island says."""
from harness import wait

NAME = "agent"

AMBER, GREEN, RED = (255, 176, 32), (61, 220, 132), (255, 92, 92)


def has_colour(pixels, colour):
    return any(all(abs(a - b) <= 60 for a, b in zip(pixel, colour)) for pixel in pixels)


def vivid(pixels):
    """How many pixels are clearly coloured, as highlighted code is."""
    return sum(max(pixel) - min(pixel) > 70 for pixel in pixels)


def send(t, text):
    t.island.click("agent-input")
    t.desk.type(text)
    t.desk.key("Return")


def run(t):
    island, desk = t.island, t.desk
    app = t.app({"agent_approval": "ask"})
    transcript = lambda: island.region(-195, 80, 195, 375)
    mark = lambda: island.region(46, 6, 86, 26)  # the closed island's right side
    blank = island.still(46, 6, 86, 26)

    t.check("the agent tab starts the agent", island.tab("agent") and wait.until(
        lambda: app.messages("session/new")))
    empty = island.still(-195, 80, 195, 375)
    send(t, "hello there")
    t.check("a message reaches the agent", app.prompted("hello there"))
    t.check("and the reply is shown", wait.until(lambda: transcript() != empty))
    plain = vivid(transcript())
    send(t, "code please")
    t.check("code in a reply is highlighted", wait.until(lambda: vivid(transcript()) > plain + 30))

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

    send(t, "edit the greeting")
    wait.until(lambda: app.messages("session/prompt")[-1]["params"]["prompt"][0]["text"] == "edit the greeting")
    wait.settle(1.0)
    t.check("an edit waits to be approved", not app.permission_answers())
    t.check("the approval card shows the change", has_colour(transcript(), AMBER))
    island.close()
    t.check("the closed island's mark turns amber meanwhile", wait.until(lambda: has_colour(mark(), AMBER)))
    island.open()
    island.click("agent-input")
    desk.key("ctrl+Return")
    t.check("Ctrl+Enter allows it once", wait.until(lambda: app.permission_answers() == ["yes"]),
            app.permission_answers())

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
    wait.until(lambda: app.messages("session/prompt")[-1]["params"]["prompt"][0]["text"] == "wait to be stopped")
    wait.settle(0.5)
    island.click("agent-send")
    t.check("the stop button cancels the turn", wait.until(lambda: app.messages("session/cancel")))

    sessions = len(app.messages("session/new"))
    island.click("agent-new")
    send(t, "a fresh start")
    t.check("New chat starts a new session", app.prompted("a fresh start")
            and len(app.messages("session/new")) > sessions)
    t.check("chats are saved", wait.until(lambda: "hello there" in str(app.saved("agent_history.json"))))
    island.click("agent-history")
    listed = transcript()
    island.click("agent-history-search")
    desk.type("fresh")
    t.check("and saved chats are searched", wait.until(lambda: transcript() != listed))

    allowed = t.app()
    island.tab("agent")
    send(t, "edit the greeting")
    t.check("by default the agent may edit without asking",
            wait.until(lambda: allowed.permission_answers() == ["yes"]), allowed.permission_answers())
    denied = t.app({"agent_approval": "auto-deny"})
    island.tab("agent")
    send(t, "edit the greeting")
    t.check("and may be told to refuse", wait.until(lambda: denied.permission_answers() == ["no"]),
            denied.permission_answers())
