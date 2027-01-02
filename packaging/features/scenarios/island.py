"""The island itself: its two shapes, opening on hover, its tabs, and one instance at a time."""
from harness import wait

NAME = "island"


def run(t):
    app = t.app()
    island, desk = t.island, t.desk
    centre = island.centre
    t.check("the closed island is drawn at the top centre", sum(desk.pixel(centre, 4)) < 12)
    t.check("beside it the desktop shows", desk.shows_desktop(centre - 300, 4))
    t.check("hovering opens it", island.open())
    t.check("moving away closes it", island.close())

    below = desk.catcher((centre - 230, 130, 80, 60))  # inside the island's window, outside the island
    desk.click(centre - 190, 160)
    t.check("a click beside the closed island passes through to the window underneath",
            wait.until(below.clicks))
    under = desk.catcher((centre - 40, 4, 80, 20))
    island.open()
    desk.click(centre, 12)
    wait.settle(0.5)
    t.check("a click on the island stays with it", under.clicks() == 0)

    for name in ("shelf", "timer", "clipboard", "agent", "search", "music"):
        t.check(f"clicking the {name} tab shows it", island.tab(name))
    desk.move(centre, 80)
    desk.swipe(forward=True)
    t.check("a two-finger swipe moves to the next tab", island.shows_tab("shelf"))
    desk.swipe(forward=False)
    t.check("and a swipe the other way moves back", island.shows_tab("music"))
    island.close()

    again = app.launch_again()
    t.check("a second launch hands over and ends", again.returncode == 0, again.stderr.decode()[-200:])
    t.check("leaving the one island", app.running() and len(desk.windows("SONA")) <= 1)  # none while resting

    t.app({"shape": "pill"})
    t.check("as a pill the island floats below the top edge",
            desk.shows_desktop(centre, 1) and sum(desk.pixel(centre, 16)) < 12)
