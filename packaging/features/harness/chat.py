"""What the agent checks share: asking the agent, and what its approval card looks like."""
from . import wait

AMBER = (255, 176, 32)  # the closed island's mark while the agent waits for an answer
FRAME = (176, 124, 42)  # round the approval card
# The words that make the stand-in agent ask to edit a file, or to run a command.
EDIT, RUN = "edit the greeting", "run the checks"
REMOVED, ADDED = (52, 20, 20), (18, 44, 28)  # behind a diff's removed and added lines


def has_colour(pixels, colour, tolerance=60):
    return any(all(abs(a - b) <= tolerance for a, b in zip(pixel, colour)) for pixel in pixels)


def transcript(t):
    """The chat's messages, as pixels."""
    return t.island.region(-195, 80, 195, 375)


def send(t, text):
    t.island.click("agent-input")
    t.desk.type(text)
    t.desk.key("Return")


def card_up(t):
    """Waits for the approval card."""
    return wait.until(lambda: has_colour(transcript(t), FRAME, 8))


def shows_diff(t):
    picture = transcript(t)
    return has_colour(picture, REMOVED, 6) and has_colour(picture, ADDED, 6)


def use(t, app, words, answer=None):
    """Has the agent edit or run, answering its approval card with `answer` ("allow" or "deny")
    where one is expected, and returns (whether the agent asked, whether it might)."""
    before = len(app.tools_used())
    send(t, words)
    if answer:
        if not card_up(t):
            return "no approval card"
        if answer == "allow":
            t.desk.key("ctrl+Return")
        else:
            t.island.click("agent-reject")
    if not wait.until(lambda: len(app.tools_used()) > before):
        return "no answer"
    wait.settle(0.5)  # the turn ends, and the composer takes the next message
    return app.tools_used()[before][1:]
