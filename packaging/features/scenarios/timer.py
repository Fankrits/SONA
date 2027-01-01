"""Timer: presets and steps, pause, reset and adjusting, and what happens when the time is up. The
app's clock is moved forward, so that the minutes pass at once."""
from harness import wait

NAME = "timer"

MINUTE = 60


def run(t):
    settings_page(t)
    counting(t)


def settings_page(t):
    island = t.island
    app = t.app()
    t.change("Timer", "timer-open-when-done", "timer-sound")
    chosen = lambda: (app.setting("open_when_done"), app.setting("timer_sound"))
    t.check("the timer's choices are saved", wait.until(lambda: chosen() == (False, True)), chosen())
    island.open()
    tabs = island.tab_count()
    island.close()
    t.change("Timer", "timer-show")
    island.open()
    t.check("the timer can be taken off the island",
            app.setting("timer") is False and island.tab_count() == tabs - 1, island.tab_count())


def counting(t):
    island = t.island
    app = t.app({"timer_sound": True}, clock=True)
    countdown = lambda: island.region(40, 6, 96, 26)  # the closed island's right side
    idle = island.still(40, 6, 96, 26)

    def start(preset, *steps):
        island.tab("timer")
        island.click(f"timer-{preset}")
        for step in steps:
            island.click(f"timer-{step}")
        island.click("timer-start")
        island.close()

    def press(button):
        island.open()
        island.click(f"timer-{button}")
        island.close()

    def ends_after(minutes, what):
        """The running timer ends `minutes` from now: not before, and then the island opens."""
        app.clock.advance(minutes * MINUTE - 30)
        early = island.is_open()
        app.clock.advance(45)
        t.check(what, not early and wait.until(island.is_open), "it ended early" if early else "it did not end")
        press("dismiss")

    def ticking():
        first = countdown()
        wait.settle(1.6)
        return countdown() != first

    island.tab("timer")
    t.check("the timer tab offers Start", island.shows_tab("timer"))
    start("5m")
    t.check("a running timer counts down on the closed island", countdown() != idle and ticking())
    press("pause")
    t.check("pause holds it", not ticking())
    press("pause")
    t.check("and resume lets it run again", ticking())
    press("reset")
    t.check("Reset clears the timer", wait.until(lambda: countdown() == idle))
    if app.clock is None:
        t.skip("the timer running out", t.desk.clock_missing)
        return

    start("5m")
    ends_after(5, "it opens the island when the 5 minutes are up")
    t.check("and rings", wait.until(lambda: app.calls("pw-play")))
    for preset, minutes in (("10m", 10), ("30m", 30), ("1hr", 60)):
        start(preset)
        ends_after(minutes, f"the {preset} preset runs for that long")
    start("10m", "plus")
    ends_after(15, "+ adds five minutes before starting")
    start("10m", "minus")
    ends_after(5, "and − takes five away")

    start("5m")
    press("plus")
    ends_after(10, "+ while it runs adds five minutes")
    start("10m")
    press("minus")
    ends_after(5, "and − while it runs takes five away")

    start("5m")
    press("pause")
    app.clock.advance(60 * MINUTE)
    waited = not island.is_open()
    press("pause")
    t.check("a paused timer waits", waited)
    ends_after(5, "and goes on with the time it had")

    start("5m")
    press("reset")
    app.clock.advance(10 * MINUTE)
    t.check("a reset timer never ends", not island.is_open())

    quiet = t.app({"open_when_done": False}, clock=True)
    start("5m")
    quiet.clock.advance(6 * MINUTE)
    t.check("the island can be told to stay closed when a timer ends",
            countdown() != idle and not island.is_open())
    t.check("and no sound plays unless asked for", not quiet.calls("pw-play"))
