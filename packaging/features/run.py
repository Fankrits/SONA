#!/usr/bin/env python3
"""Tries every feature of SONA on a desktop of its own: it clicks, types, drags and copies, stands
in for the music player, the agent, the file chooser and the network, and checks what happens.

    python3 packaging/features/run.py PROGRAM [--only AREA ...] [--shots FOLDER]

PROGRAM is SONA itself, installed or built. It exits 1 if a check failed, with a screenshot of
each failure in --shots. What a system needs for it is named in harness/linux.py and
harness/windows.py. macOS is not covered: packaging/macos/smoke-test.sh and selftest.sh check it.
"""
import argparse
import os
import sys
import tempfile
import traceback
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
sys.dont_write_bytecode = True  # the test leaves the checkout as it found it, as do its stand-ins
os.environ["PYTHONDONTWRITEBYTECODE"] = "1"

import scenarios  # noqa: E402
from harness.app import App  # noqa: E402
from harness.report import Report  # noqa: E402
from harness.ui import Island, SettingsWindow  # noqa: E402


class Context:
    """What one scenario works with."""

    def __init__(self, desk, report, program, folder):
        self.desk = desk
        self.program = program
        self.folder = folder
        self.island = Island(desk)
        self.window = SettingsWindow(desk)
        self.check = report.check
        self.skip = report.skip
        self.apps = []

    def stop_apps(self):
        for app in self.apps:
            app.stop()

    def app(self, settings=None, tray=False, clock=False, prepare=None):
        """Starts SONA in a new home folder, after ending the one before it: only one can run."""
        self.stop_apps()
        self.island.rest()
        app = App(self.desk, self.program, self.folder / str(len(self.apps) + 1), settings, clock)
        self.apps.append(app)
        if prepare:
            prepare(app)
        if tray:
            self.desk.tray(app)
        return app.start()

    def settings(self, page):
        """Opens the Settings window on `page`, from the island's gear."""
        self.island.open()
        self.island.click("tab-settings")
        if not self.window.wait():
            raise RuntimeError("the gear did not open the Settings window")
        self.window.click(page)

    def change(self, page, *controls):
        """Clicks `controls` on a page of the Settings window, then closes it."""
        self.settings(page)
        for control in controls:
            self.window.click(control)
        self.window.close()
        self.island.close()

    def cleanup(self):
        self.stop_apps()
        self.desk.stop_helpers()


def desktop(folder):
    if sys.platform == "win32":
        from harness.windows import Desktop
    else:
        from harness.linux import Desktop
    return Desktop(folder)


def main():
    parser = argparse.ArgumentParser(description="Tries every feature of SONA.")
    parser.add_argument("program", type=Path, help="SONA, installed or built")
    parser.add_argument("--only", nargs="+", choices=[module.NAME for module in scenarios.ALL])
    parser.add_argument("--shots", type=Path, default=Path("feature-shots"))
    args = parser.parse_args()
    args.shots.mkdir(parents=True, exist_ok=True)

    with tempfile.TemporaryDirectory(prefix="sona-features-", ignore_cleanup_errors=True) as temporary:
        folder = Path(temporary)
        desk = desktop(folder)
        report = Report(lambda name: desk.screenshot(args.shots / f"{name}.png"))
        try:
            for module in scenarios.ALL:
                if args.only and module.NAME not in args.only:
                    continue
                report.section(module.NAME)
                context = Context(desk, report, args.program.resolve(), folder / module.NAME)
                try:
                    module.run(context)
                except Exception:  # one broken scenario must not stop the others
                    traceback.print_exc()
                    report.check("the scenario ran to its end", False)
                finally:
                    context.cleanup()
        finally:
            desk.close()
    return report.summary()


if __name__ == "__main__":
    sys.exit(main())
