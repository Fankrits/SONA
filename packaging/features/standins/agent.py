#!/usr/bin/env python3
"""A coding agent that speaks ACP, installed as `opencode` for the feature test.

What it does follows the first word of the message:
    code   replies with a highlighted code block
    edit   shows a change as a diff and asks to make it
    fail   answers with an error
    wait   stays busy until the file `release` appears or the turn is cancelled
    else   repeats the message and names the attached files

Every line it receives is appended to agent.jsonl in the folder $SONA_TEST_DIR.
"""
import json
import os
import queue
import sys
import threading
from pathlib import Path

WORK = Path(os.environ["SONA_TEST_DIR"])
SESSION = "stand-in-session"
PERMISSION_ID = 900
incoming = queue.Queue()


def listen():
    """Reads SONA's messages as they come, so that a turn can wait for one and be cancelled."""
    for line in sys.stdin.buffer:
        with open(WORK / "agent.jsonl", "ab") as log:
            log.write(line.rstrip(b"\r\n") + b"\n")
        incoming.put(json.loads(line))
    incoming.put(None)


def receive(timeout=None):
    """The next message, or None after `timeout` seconds without one."""
    try:
        message = incoming.get(timeout=timeout)
    except queue.Empty:
        return None
    if message is None:
        sys.exit(0)  # SONA ended
    return message


def send(**message):
    sys.stdout.buffer.write((json.dumps({"jsonrpc": "2.0", **message}) + "\n").encode())
    sys.stdout.flush()


def update(event, **fields):
    send(method="session/update", params={"sessionId": SESSION, "update": {"sessionUpdate": event, **fields}})


def say(text):
    update("agent_message_chunk", content={"type": "text", "text": text})


def change_a_file():
    diff = {"type": "diff", "path": str(WORK / "greeting.py"), "oldText": "print('hi')\n",
            "newText": "print('hello, world')\n"}
    call = {"toolCallId": "edit-1", "title": "Edit greeting.py", "kind": "edit"}
    update("tool_call", status="pending", content=[diff], **call)
    send(id=PERMISSION_ID, method="session/request_permission", params={
        "sessionId": SESSION,
        "toolCall": {**call, "content": [diff]},
        "options": [{"optionId": "yes", "name": "Allow", "kind": "allow_once"},
                    {"optionId": "no", "name": "Reject", "kind": "reject_once"}],
    })
    while True:
        answer = receive()
        if answer.get("method") == "session/cancel":
            return "cancelled"
        if answer.get("id") == PERMISSION_ID:
            break
    allowed = answer.get("result", {}).get("outcome", {}).get("optionId") == "yes"
    update("tool_call_update", status="completed" if allowed else "failed", **call)
    say("Permission: allowed." if allowed else "Permission: rejected.")
    return "end_turn"


def stay_busy():
    """Waits for the file `release`; the word fail in it ends the turn with an error."""
    say("Working on it.")
    release = WORK / "release"
    while not release.exists():
        message = receive(timeout=0.2)
        if message and message.get("method") == "session/cancel":
            return "cancelled"
    outcome = release.read_text().strip()
    release.unlink()
    if outcome == "fail":
        return "fail"
    say(" Done.")
    return "end_turn"


def answer_prompt(request):
    parts = request["params"]["prompt"]
    text = next(part["text"] for part in parts if part["type"] == "text")
    if text.startswith("Previous conversation context"):
        text = text.rsplit("\nUser: ", 1)[-1]  # after a restart the app sends a recap first
    words = text.split()
    first = words[0] if words else ""
    if first == "edit":
        stop = change_a_file()
    elif first == "wait":
        stop = stay_busy()
    elif first == "fail":
        stop = "fail"
    elif first == "code":
        say("Here is a function:\n\n```python\ndef add(a, b):\n    return a + b  # sum\n```\n")
        stop = "end_turn"
    else:
        names = [part["name"] for part in parts if part["type"] != "text"]
        say(f"You said: **{text}**" + (f"\n\nAttached: {', '.join(names)}" if names else ""))
        stop = "end_turn"
    if stop == "fail":
        send(id=request["id"], error={"code": -32000, "message": "The stand-in agent failed, as asked."})
    else:
        send(id=request["id"], result={"stopReason": stop})


def main():
    threading.Thread(target=listen, daemon=True).start()
    while True:
        message = receive()
        method = message.get("method")
        if method == "initialize":
            send(id=message["id"], result={"protocolVersion": 1, "agentInfo": {"name": "Stand-in"}})
        elif method == "session/new":
            send(id=message["id"], result={"sessionId": SESSION})
            update("available_commands_update", availableCommands=[
                {"name": "review", "description": "Review the changes"},
                {"name": "explain", "description": "Explain a file"},
            ])
        elif method == "session/prompt":
            answer_prompt(message)
        elif "id" in message and method:
            send(id=message["id"], result={})


if __name__ == "__main__":
    main()
