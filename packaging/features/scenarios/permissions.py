"""Tool permissions: under each setting, whether an agent asks before it edits or runs, and what
SONA answers it."""
from harness import wait
from harness.chat import EDIT, RUN, use

NAME = "permissions"

# What an edit and a command come to: the answer to give on an approval card (None where none
# should show), then (whether the agent asked, whether it might).
FREE = (None, (False, True))  # the agent does not ask
ANSWERED = (None, (True, True))  # it asks, and SONA answers for you
CARD = ("allow", (True, True))  # you are asked
REFUSED = (None, (True, False))  # SONA refuses for you

# For each agent, what its edit and command come to under Ask first, Auto-edit, Read only and
# Allow all. Each protocol says what may be done unasked in its own way.
TABLE = {
    "opencode": {"ask": (CARD, CARD), "accept-edits": (FREE, CARD), "auto-deny": (REFUSED, REFUSED),
                 "auto-allow": (FREE, FREE)},
    "claude": {"ask": (CARD, CARD), "accept-edits": (FREE, CARD), "auto-deny": (REFUSED, REFUSED),
               "auto-allow": (ANSWERED, ANSWERED)},
    "codex": {"ask": (CARD, CARD), "accept-edits": (CARD, CARD), "auto-deny": (REFUSED, REFUSED),
              "auto-allow": (FREE, FREE)},
    "cursor": {"ask": (CARD, CARD), "accept-edits": (FREE, CARD), "auto-deny": (REFUSED, REFUSED),
               "auto-allow": (ANSWERED, ANSWERED)},
}
LABELS = {"ask": "Ask first", "accept-edits": "Auto-edit", "auto-deny": "Read only", "auto-allow": "Allow all"}


def run(t):
    for preset, levels in TABLE.items():
        for level, expected in levels.items():
            app = t.app({"agent_preset": preset, "agent_approval": level})
            t.island.tab("agent")
            got = tuple(use(t, app, words, answer) for words, (answer, _) in zip((EDIT, RUN), expected))
            t.check(f"{preset}, {LABELS[level]}: edit and command", got == tuple(result for _, result in expected), got)
    changed_while_running(t)


def changed_while_running(t):
    """The Settings control takes effect on an agent already running."""
    island = t.island
    for preset in ("claude", "opencode"):
        app = t.app({"agent_preset": preset})
        island.tab("agent")
        first = use(t, app, EDIT)
        t.change("Agent", "permissions-read")
        island.tab("agent")
        then = use(t, app, EDIT)
        t.change("Agent", "permissions-ask")
        island.tab("agent")
        last = use(t, app, RUN, "allow")
        t.check(f"{preset} follows a change of permissions", (first[1], then, last)
                == (True, (True, False), (True, True)) and wait.until(lambda: app.setting("agent_approval") == "ask"),
                (first, then, last, app.setting("agent_approval")))
