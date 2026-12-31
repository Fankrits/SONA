"""Search: apps, files, links, the web and sums, from the shortcut that opens it anywhere."""
from harness import wait

NAME = "search"


def search(t, query):
    """Opens search with its shortcut and types `query`."""
    t.island.close()
    t.desk.key("ctrl+alt+space")
    wait.until(lambda: t.island.shows_tab("search"))
    t.desk.type(query)
    wait.settle(1.2)  # files are looked for in the background


def opened(app, wanted):
    """Whether the system was asked to open something that `wanted` accepts."""
    return wait.until(lambda: any(wanted(args[0]) for args in app.calls("xdg-open")))


def run(t):
    island, desk = t.island, t.desk

    def prepare(app):
        (app.home / "Documents").mkdir()
        (app.home / "Documents/quarterly-probe.txt").write_text("report")
        desk.add_application(app.home, "Feature Probe", "probe-app-started")

    app = t.app(prepare=prepare)
    desk.key("ctrl+alt+space")
    t.check("Ctrl+Alt+Space opens search from anywhere", wait.until(lambda: island.shows_tab("search")))
    search(t, "feature probe")
    desk.key("Return")
    t.check("an application is found and started", opened(app, lambda a: a == "probe-app-started"),
            app.calls("xdg-open"))
    search(t, "quarterly-probe")
    desk.key("Return")
    t.check("a file is found and opened", opened(app, lambda a: a.endswith("/Documents/quarterly-probe.txt")),
            app.calls("xdg-open"))
    search(t, "example.com/page")
    desk.key("Return")
    t.check("a link is opened", opened(app, lambda a: a == "https://example.com/page"), app.calls("xdg-open"))
    search(t, "island language")
    desk.key("Return")
    t.check("anything else searches the web",
            opened(app, lambda a: a.startswith("https://www.google.com/search") and "island" in a),
            app.calls("xdg-open"))

    for sum_, answer in (("12*(3+4)", b"84"), ("200+10%", b"220"), ("2^10", b"1024")):
        desk.copy("before")
        search(t, sum_)
        desk.key("Return")
        t.check(f"{sum_} is worked out and copied", wait.until(lambda: desk.clipboard() == answer), desk.clipboard())

    other = t.app({"search_engine": "duckduckgo"})
    search(t, "island language")
    desk.key("Return")
    t.check("the chosen search engine is used", opened(other, lambda a: "duckduckgo.com" in a),
            other.calls("xdg-open"))
