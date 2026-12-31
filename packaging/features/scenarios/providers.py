"""The agents SONA chats with: each preset, switching between them and their models, and ones added
by their command."""
from harness import wait
from harness.chat import EDIT, send, use

NAME = "providers"

# Each preset's program, and how SONA starts it.
PRESETS = {
    "antigravity": ("agy", ["acp"]),
    "claude": ("claude", ["--input-format=stream-json", "--permission-prompt-tool=stdio"]),
    "codex": ("codex", ["app-server"]),
    "cursor": ("cursor-agent", ["acp"]),
}


def run(t):
    presets(t)
    switching(t)
    added(t)


def presets(t):
    island = t.island
    for preset, (program, args) in PRESETS.items():
        app = t.app({"agent_preset": preset, "agent_approval": "ask"})
        island.tab("agent")
        started = wait.until(lambda: app.records("started", program))
        t.check(f"{preset} is run as {program}", started and set(args) <= set(started[0]["args"]), started)
        send(t, "hello there")
        t.check(f"{preset} answers a message", app.prompted("hello there", program))
        wait.settle(0.5)
        result = use(t, app, EDIT, "allow")
        t.check(f"{preset} waits to edit until allowed", result == (True, True), result)
        island.click("agent-model")
        island.click("model-2")
        send(t, "with the other model")
        app.prompted("with the other model", program)
        models = [line.get("model") for line in app.records("model", program) + app.records("prompt", program)]
        t.check(f"{preset} is told the model picked", "beta" in models and app.setting("agent_model") == "beta",
                (models, app.setting("agent_model")))


def switching(t):
    island = t.island
    app = t.app()  # OpenCode
    island.tab("agent")
    wait.until(lambda: app.records("session", "opencode"))
    wait.settle(0.5)
    island.click("agent-model")
    island.click("picker-claude")
    t.check("the model list switches agents", wait.until(lambda: app.records("session", "claude"))
            and app.setting("agent_preset") == "claude", app.setting("agent_preset"))
    send(t, "after switching")
    t.check("and the new one answers", app.prompted("after switching", "claude"))
    wait.settle(0.5)
    island.click("agent-model")
    island.click("picker-setup")
    t.check("its Setup button opens the Agent settings", t.window.wait() and t.window.shows_page("Agent"))
    t.window.close()


def added(t):
    island, desk = t.island, t.desk
    app = t.app()
    t.settings("Agent")
    t.window.click("agent-add")  # which shows the catalog, and the field for a command
    t.window.click("agent-command")
    desk.type("my-agent --acp")
    t.window.click("agent-connect")
    started = wait.until(lambda: app.records("started", "my-agent"))
    t.check("an agent is added by its command", started and started[0]["args"] == ["--acp"]
            and app.setting("agent_preset") == "custom" and app.setting("agent_command") == "my-agent --acp",
            (started, app.setting("agent_preset"), app.setting("agent_command")))
    t.window.close()
    island.tab("agent")
    send(t, "hello from mine")
    t.check("and it answers", app.prompted("hello from mine", "my-agent"), app.prompts())

    app = t.app()
    t.settings("Agent")
    t.window.click("agent-add")
    t.window.click("catalog-gemini")
    t.check("an installed agent is added from the catalog", wait.until(lambda: app.records("session", "gemini"))
            and app.setting("agent_command") == "gemini --acp", app.setting("agent_command"))
    t.window.close()
