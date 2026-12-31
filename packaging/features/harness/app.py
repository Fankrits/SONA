"""One run of SONA in a home folder of its own, so that nothing carries over between scenarios."""
import json
import subprocess

from . import wait


class App:
    def __init__(self, desk, binary, folder, settings=None, clock=False):
        self.desk = desk
        self.binary = str(binary)
        self.home = folder / "home"
        self.work = folder / "work"  # what the stand-ins read and write
        self.home.mkdir(parents=True)
        self.work.mkdir()
        desk.install_standins(self.home)
        self.env = desk.environment(self.home, self.work)
        self.clock = desk.clock(self.work, self.env) if clock else None
        self.config = desk.config_folder(self.home)
        self.config.mkdir(parents=True)
        (self.config / "settings.json").write_text(json.dumps(settings or {}))
        self.process = None

    # ---- The program ----

    def start(self):
        with open(self.work / "app.log", "ab") as log:
            self.process = subprocess.Popen([self.binary], env=self.env, cwd=self.home, stdout=log,
                                            stderr=subprocess.STDOUT)
        wait.until(self.desk.island_drawn, timeout=30)
        wait.settle(1.0)  # the native window, the hotkeys and the tray icon follow the first frame
        return self

    def stop(self):
        if self.process and self.process.poll() is None:
            self.process.terminate()
            try:
                self.process.wait(5)
            except subprocess.TimeoutExpired:
                self.process.kill()
                self.process.wait()

    def restart(self):
        self.stop()
        return self.start()

    def running(self):
        return self.process.poll() is None

    def launch_again(self, *args):
        """Starts the program a second time, as `sona --search` does."""
        return subprocess.run([self.binary, *args], env=self.env, cwd=self.home, timeout=20,
                              capture_output=True)

    # ---- What it saved ----

    def saved(self, name):
        try:
            return json.loads((self.config / name).read_text(encoding="utf-8"))
        except (FileNotFoundError, json.JSONDecodeError):
            return None

    def setting(self, key):
        return (self.saved("settings.json") or {}).get(key)

    def shelf(self):
        return (self.saved("shelf.json") or {}).get("files", [])

    # ---- The stand-ins ----

    def give(self, name, value):
        """Hands a stand-in its data: player.json, release.json or chooser.json."""
        partial = self.work / f".{name}"
        partial.write_text(json.dumps(value))
        partial.replace(self.work / name)

    def _lines(self, name):
        try:
            text = (self.work / name).read_text(encoding="utf-8")
        except FileNotFoundError:
            return []
        return [json.loads(line) for line in text.splitlines() if line.endswith("}")]

    def calls(self, program):
        """The argument lists `program` was run with, oldest first."""
        return [call["args"] for call in self._lines("calls.jsonl") if call["program"] == program]

    def called(self, program, *args):
        return wait.until(lambda: list(args) in self.calls(program))

    def messages(self, method):
        return [m for m in self._lines("agent.jsonl") if m.get("method") == method]

    def prompts(self):
        """Every message the agent got, as (text, names of the attached files)."""
        found = []
        for message in self.messages("session/prompt"):
            parts = message["params"]["prompt"]
            text = next(p["text"] for p in parts if p["type"] == "text")
            text = text.rsplit("\nUser: ", 1)[-1] if text.startswith("Previous conversation") else text
            found.append((text, [p["name"] for p in parts if p["type"] != "text"]))
        return found

    def prompted(self, text):
        """The attached files of the message `text`, once the agent has it, else None."""
        return wait.until(lambda: next(((names,) for said, names in self.prompts() if said == text), None))

    def permission_answers(self):
        return [m["result"]["outcome"].get("optionId") for m in self._lines("agent.jsonl")
                if m.get("id") == 900 and "result" in m]
