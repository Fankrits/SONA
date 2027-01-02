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
        except (FileNotFoundError, PermissionError, json.JSONDecodeError):  # Windows locks a file being replaced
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
        wait.replace(partial, self.work / name)
        if name == "player.json":
            self.desk.show_player(self)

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

    def opened(self):
        """What SONA asked the system to open, oldest first."""
        return [args[0] for args in self.calls("xdg-open") if args]

    def player_commands(self):
        """What the music player was asked, as (command, source) or ("seek", source, seconds)."""
        return [tuple(args) for args in self.calls("player")]

    def media_script(self):
        """On Windows, the media helper script SONA started its stand-in with, once it has."""
        try:
            return (self.work / "media.ps1").read_text(encoding="utf-8")
        except FileNotFoundError:
            return None

    def asked(self, command, source="auto"):
        """Whether the music player gets `command` for `source`."""
        return wait.until(lambda: any(made[:2] == (command, source) for made in self.player_commands()))

    def records(self, event, agent=None):
        """The `event` lines the stand-in agents (or the one called `agent`) wrote, oldest first."""
        return [line for line in self._lines("agent.jsonl")
                if line["event"] == event and agent in (None, line["agent"])]

    def prompts(self):
        """Every message the agents got, as (text, names of the attached files)."""
        return [(line["text"], line["files"]) for line in self.records("prompt")]

    def prompted(self, text, agent=None):
        """The attached files of the message `text`, once an agent (or `agent`) has it, else None."""
        return wait.until(lambda: next(
            ((line["files"],) for line in self.records("prompt", agent) if line["text"] == text), None))

    def tools_used(self):
        """Each tool an agent asked about or used, as (kind, whether it asked, whether it might)."""
        return [(line["kind"], line["asked"], line["allowed"]) for line in self.records("permission")]
