#!/usr/bin/env python3
"""A coding agent for the feature test, installed under each name SONA runs an agent by, and
speaking that agent's protocol: Claude Code's stream-json as `claude`, Codex's app-server as
`codex`, and ACP as anything else (OpenCode, Antigravity, Cursor and agents the user adds).

What it does follows the first word of the message:
    code   replies with a highlighted code block
    edit   shows a change as a diff and makes it, asking first where it must
    run    runs a command, asking first where it must
    fail   answers with an error
    wait   stays busy until the file `release` appears or the turn is cancelled
    else   repeats the message and names the attached files

As the real agents do, it asks about what its settings say to ask about: OpenCode's come in
OPENCODE_CONFIG_CONTENT, Codex's with each new thread, and the others' as a permission mode.

What SONA asks of it is recorded, one line each, in agent.jsonl in the folder $SONA_TEST_DIR.
"""
import json
import os
import queue
import sys
import threading
from pathlib import Path

WORK = Path(os.environ["SONA_TEST_DIR"])
MODELS = (("alpha", "Alpha"), ("beta", "Beta"))
COMMANDS = (("review", "Review the changes"), ("explain", "Explain a file"))
CODE = "Here is a function:\n\n```python\ndef add(a, b):\n    return a + b  # sum\n```\n"
FAILURE = "The stand-in agent failed, as asked."
OLD, NEW = "print('hi')\n", "print('hello, world')\n"
TITLES = {"edit": "Edit greeting.py", "run": "make check"}


class Agent:
    """What the protocols share: reading messages as they come, recording, and what a turn does.
    Each protocol answers messages (`handle`), replies (`say`), shows a tool (`show`), says whether
    it asks before using one (`must_ask`), asks (`ask`) and tells a cancellation (`cancels`)."""

    def __init__(self, name):
        self.name = name
        self.incoming = queue.Queue()

    def record(self, event, **fields):
        line = json.dumps({"agent": self.name, "event": event, **fields})
        with open(WORK / "agent.jsonl", "a", encoding="utf-8") as log:
            log.write(line + "\n")

    def listen(self):
        """Reads SONA's messages as they come, so that a turn can wait for one and be cancelled."""
        for line in sys.stdin.buffer:
            self.incoming.put(json.loads(line))
        self.incoming.put(None)

    def receive(self, timeout=None):
        """The next message, or None after `timeout` seconds without one."""
        try:
            message = self.incoming.get(timeout=timeout)
        except queue.Empty:
            return None
        if message is None:
            sys.exit(0)  # SONA ended
        return message

    def send(self, message):
        sys.stdout.buffer.write((json.dumps(message) + "\n").encode())
        sys.stdout.flush()

    def run(self):
        threading.Thread(target=self.listen, daemon=True).start()
        while True:
            self.handle(self.receive())

    def wait_for(self, wanted):
        """The message `wanted` accepts, or None if the turn is cancelled first."""
        while True:
            message = self.receive()
            if wanted(message):
                return message
            if self.cancels(message):
                return None
            self.handle(message)

    def turn(self, text, files, model=None):
        """Answers the message `text`: returns "done", "cancelled" or "failed"."""
        recap = ""
        if text.startswith("Previous conversation context"):
            recap, text = text.rsplit("\nUser: ", 1)  # a new session is told the chat so far
        self.record("prompt", text=text, files=files, model=model, recap=recap)
        first = (text.split() or [""])[0]
        if first in TITLES:
            return self.use_tool(first)
        if first == "wait":
            return self.stay_busy()
        if first == "fail":
            return "failed"
        if first == "code":
            self.say(CODE)
        else:
            attached = f"\n\nAttached: {', '.join(files)}" if files else ""
            self.say(f"You said: **{text}**{attached}")
        return "done"

    def use_tool(self, kind):
        asked = self.must_ask(kind)
        allowed = self.ask(kind) if asked else True
        if allowed is None:
            return "cancelled"
        self.record("permission", kind=kind, asked=asked, allowed=allowed)
        self.show(kind, allowed, asked)
        self.say("Permission: allowed." if allowed else "Permission: rejected.")
        return "done"

    def stay_busy(self):
        """Waits for the file `release`; the word fail in it ends the turn with an error."""
        self.say("Working on it.")
        release = WORK / "release"
        while not release.exists():
            message = self.receive(timeout=0.2)
            if message is None:
                continue
            if self.cancels(message):
                return "cancelled"
            self.handle(message)
        outcome = release.read_text().strip()
        release.unlink()
        if outcome == "fail":
            return "failed"
        self.say(" Done.")
        return "done"

    def split_files(self, text):
        """A message with attached files, as the protocols without a part for them send it."""
        text, _, listed = text.partition("\n\nAttached files:\n- ")
        return text, [Path(path).name for path in listed.split("\n- ")] if listed else []


class Acp(Agent):
    """The Agent Client Protocol: JSON-RPC, one message to a line."""

    SESSION = "stand-in-session"
    ASK = 900  # the id of a permission request

    def __init__(self, name):
        super().__init__(name)
        self.mode = "default"
        # OpenCode takes what to ask about as it starts, and by default asks about nothing.
        rules = json.loads(os.environ.get("OPENCODE_CONFIG_CONTENT") or "{}").get("permissions", [])
        self.asked_about = sorted({r["action"] for r in rules if r["effect"] == "ask"})
        self.record("started", args=sys.argv[1:], asks=self.asked_about if name == "opencode" else None)

    def rpc(self, **message):
        self.send({"jsonrpc": "2.0", **message})

    def update(self, event, **fields):
        self.rpc(method="session/update",
                 params={"sessionId": self.SESSION, "update": {"sessionUpdate": event, **fields}})

    def handle(self, message):
        method, ident = message.get("method"), message.get("id")
        params = message.get("params", {})
        if method == "initialize":
            self.rpc(id=ident, result={"protocolVersion": 1, "agentInfo": {"name": "Stand-in"}})
        elif method == "session/new":
            self.new_session(ident)
        elif method == "session/set_model":
            self.record("model", model=params["modelId"])
            self.rpc(id=ident, result={})
        elif method == "session/set_mode":
            self.mode = params["modeId"]
            self.record("mode", mode=self.mode)
            self.rpc(id=ident, result={})
        elif method == "session/prompt":
            parts = params["prompt"]
            text = next(part["text"] for part in parts if part["type"] == "text")
            outcome = self.turn(text, [part["name"] for part in parts if part["type"] != "text"])
            if outcome == "failed":
                self.rpc(id=ident, error={"code": -32000, "message": FAILURE})
            else:
                self.rpc(id=ident, result={"stopReason": "cancelled" if outcome == "cancelled" else "end_turn"})
        elif method and ident is not None:
            self.rpc(id=ident, result={})

    def new_session(self, ident):
        self.record("session")
        result = {"sessionId": self.SESSION, "models": {
            "availableModels": [{"modelId": key, "name": name} for key, name in MODELS],
            "currentModelId": MODELS[0][0]}}
        if self.name != "opencode":  # which takes its rules from the start instead
            result["modes"] = {"currentModeId": self.mode, "availableModes": [
                {"id": "default", "name": "Default"}, {"id": "acceptEdits", "name": "Accept edits"},
                {"id": "plan", "name": "Plan"}]}
        self.rpc(id=ident, result=result)
        self.update("available_commands_update",
                    availableCommands=[{"name": name, "description": about} for name, about in COMMANDS])

    def say(self, text):
        self.update("agent_message_chunk", content={"type": "text", "text": text})

    def must_ask(self, kind):
        if self.name == "opencode":
            return {"edit": "edit", "run": "shell"}[kind] in self.asked_about
        return not (kind == "edit" and self.mode == "acceptEdits")

    def call(self, kind):
        content = [{"type": "diff", "path": str(WORK / "greeting.py"), "oldText": OLD, "newText": NEW}]
        return {"toolCallId": f"{kind}-1", "title": TITLES[kind], "kind": "edit" if kind == "edit" else "execute",
                "content": content if kind == "edit" else []}

    def ask(self, kind):
        self.update("tool_call", status="pending", **self.call(kind))
        self.rpc(id=self.ASK, method="session/request_permission", params={
            "sessionId": self.SESSION, "toolCall": self.call(kind),
            "options": [{"optionId": "yes", "name": "Allow", "kind": "allow_once"},
                        {"optionId": "no", "name": "Reject", "kind": "reject_once"}]})
        answer = self.wait_for(lambda m: m.get("id") == self.ASK and "method" not in m)
        return answer and answer.get("result", {}).get("outcome", {}).get("optionId") == "yes"

    def show(self, kind, allowed, asked):
        self.update("tool_call_update" if asked else "tool_call", status="completed" if allowed else "failed",
                    **self.call(kind))

    def cancels(self, message):
        if message.get("method") != "session/cancel":
            return False
        self.record("cancel")
        return True


class ClaudeCode(Agent):
    """Claude Code's `--input-format=stream-json --output-format=stream-json`."""

    def __init__(self, name):
        super().__init__(name)
        self.mode, self.asked = "default", 0
        self.record("started", args=sys.argv[1:])

    def reply(self, request_id, response=None):
        self.send({"type": "control_response",
                   "response": {"subtype": "success", "request_id": request_id, "response": response or {}}})

    def handle(self, message):
        kind = message.get("type")
        if kind == "user":
            text, files = self.split_files(message["message"]["content"][0]["text"])
            outcome = self.turn(text, files)
            result = {"type": "result", "is_error": outcome != "done"}
            if outcome == "failed":
                result["result"] = FAILURE
            if outcome == "cancelled":
                result["terminal_reason"] = "aborted_streaming"
            self.send(result)
        elif kind == "control_request":
            self.control(message["request_id"], message["request"])

    def control(self, request_id, request):
        subtype = request["subtype"]
        if subtype == "initialize":
            self.record("session")
            self.reply(request_id, {
                "models": [{"value": key, "displayName": name} for key, name in MODELS],
                "commands": [{"name": name, "description": about} for name, about in COMMANDS],
                "current_permission_mode": self.mode})
            return
        if subtype == "set_model":
            self.record("model", model=request["model"])
        elif subtype == "set_permission_mode":
            self.mode = request["mode"]
            self.record("mode", mode=self.mode)
        self.reply(request_id)

    def say(self, text):
        self.send({"type": "stream_event", "event": {
            "type": "content_block_delta", "delta": {"type": "text_delta", "text": text}}})

    def must_ask(self, kind):
        return not (kind == "edit" and self.mode == "acceptEdits")

    def tool(self, kind):
        if kind == "edit":
            return "Edit", {"file_path": str(WORK / "greeting.py"), "old_string": OLD, "new_string": NEW}
        return "Bash", {"command": TITLES[kind]}

    def ask(self, kind):
        self.asked += 1
        request_id = f"ask-{self.asked}"
        tool, given = self.tool(kind)
        self.send({"type": "control_request", "request_id": request_id, "request": {
            "subtype": "can_use_tool", "tool_name": tool, "input": given, "tool_use_id": f"{kind}-1"}})
        answer = self.wait_for(lambda m: m.get("type") == "control_response"
                               and m["response"].get("request_id") == request_id)
        return answer and answer["response"]["response"]["behavior"] == "allow"

    def show(self, kind, allowed, asked):
        tool, given = self.tool(kind)
        self.send({"type": "assistant", "message": {"content": [
            {"type": "tool_use", "id": f"{kind}-1", "name": tool, "input": given}]}})
        self.send({"type": "user", "message": {"content": [
            {"type": "tool_result", "tool_use_id": f"{kind}-1", "is_error": not allowed, "content": "ok"}]}})

    def cancels(self, message):
        if message.get("type") != "control_request" or message["request"]["subtype"] != "interrupt":
            return False
        self.record("cancel")
        self.reply(message["request_id"])
        return True


class Codex(Agent):
    """Codex's app-server: JSON-RPC without the `jsonrpc` member."""

    THREAD, TURN = "stand-in-thread", "stand-in-turn"

    def __init__(self, name):
        super().__init__(name)
        self.policy, self.asked = None, 900
        self.record("started", args=sys.argv[1:])

    def notify(self, method, params):
        self.send({"method": method, "params": params})

    def handle(self, message):
        method, ident = message.get("method"), message.get("id")
        params = message.get("params", {})
        if method == "model/list":
            self.send({"id": ident, "result": {"data": [{"id": key, "displayName": name} for key, name in MODELS]}})
        elif method == "thread/start":
            self.policy = params.get("approvalPolicy")
            self.record("session", policy=self.policy, sandbox=params.get("sandbox"))
            self.send({"id": ident, "result": {"thread": {"id": self.THREAD}}})
        elif method == "turn/start":
            self.send({"id": ident, "result": {}})
            self.notify("turn/started", {"turn": {"id": self.TURN}})
            text, files = self.split_files(params["input"][0]["text"])
            outcome = self.turn(text, files, model=params.get("model"))
            turn = {"id": self.TURN, "status": {"done": "completed", "cancelled": "interrupted"}.get(outcome, outcome)}
            if outcome == "failed":
                turn["error"] = {"message": FAILURE}
            self.notify("turn/completed", {"turn": turn})
        elif method and ident is not None:
            self.send({"id": ident, "result": {}})

    def say(self, text):
        self.notify("item/agentMessage/delta", {"delta": text})

    def must_ask(self, kind):
        return self.policy == "untrusted"  # otherwise it goes by its own settings, here: just do it

    def item(self, kind, **fields):
        if kind == "edit":
            diff = f"@@ -1 +1 @@\n-{OLD}+{NEW}"
            return {"type": "fileChange", "id": "edit-1", **fields,
                    "changes": [{"path": str(WORK / "greeting.py"), "kind": {"type": "update"}, "diff": diff}]}
        return {"type": "commandExecution", "id": "run-1", "command": TITLES[kind], **fields}

    def ask(self, kind):
        self.asked += 1
        self.notify("item/started", {"item": self.item(kind)})
        method = "item/fileChange/requestApproval" if kind == "edit" else "item/commandExecution/requestApproval"
        command = {} if kind == "edit" else {"command": TITLES[kind]}
        self.send({"id": self.asked, "method": method, "params": {"itemId": f"{kind}-1", **command}})
        answer = self.wait_for(lambda m: m.get("id") == self.asked and "method" not in m)
        return answer and answer["result"]["decision"] == "accept"

    def show(self, kind, allowed, asked):
        if not asked:
            self.notify("item/started", {"item": self.item(kind)})
        done = {"status": "completed" if allowed else "declined", "exitCode": 0}
        self.notify("item/completed", {"item": self.item(kind, **done)})

    def cancels(self, message):
        if message.get("method") != "turn/interrupt":
            return False
        self.record("cancel")
        self.send({"id": message["id"], "result": {}})
        return True


def main():
    name = Path(sys.argv[0]).stem  # the name it was installed under
    if sys.argv[1:2] == ["--as"]:  # or, from a Windows .cmd file, the name it was run by
        name = sys.argv[2]
        del sys.argv[1:3]
    {"claude": ClaudeCode, "codex": Codex}.get(name, Acp)(name).run()


if __name__ == "__main__":
    main()
