"""Search: apps, files, links, the web and sums, from the shortcut that opens it anywhere."""
from pathlib import Path

from harness import png, wait
from harness.ui import lit

NAME = "search"

GREEN = (32, 192, 64)
FOURTH_ROW = (-190, 232, 190, 262)  # where a fourth result would be
FIRST_ROW = (-190, 108, 190, 134)


def search(t, query):
    """Opens search with its shortcut and types `query`."""
    t.island.close()
    t.desk.key("ctrl+alt+space")
    wait.until(lambda: t.island.shows_tab("search"))
    t.desk.key("ctrl+a")  # closing keeps what was typed: type over it
    t.desk.type(query)
    wait.settle(1.2)  # files are looked for in the background


def opened(app, wanted):
    """Whether the system was asked to open something that `wanted` accepts."""
    return wait.until(lambda: any(wanted(target) for target in app.opened()))


def run(t):
    finding(t)
    keys(t)
    options(t)
    if t.desk.opens_links:
        links(t)
        sources(t)
    else:
        t.skip("opening links and web searches", "the harness cannot stand in for the browser here")


def finding(t):
    """Apps, files and sums."""
    island, desk = t.island, t.desk
    listed = []

    def prepare(app):
        (app.home / "Documents").mkdir()
        (app.home / f"Documents/quarterly-probe{desk.document_suffix}").write_text("report")
        listed.append(desk.add_application(app, "Feature Probe", "probe-app-started"))

    app = t.app(prepare=prepare)
    desk.key("ctrl+alt+space")
    t.check("Ctrl+Alt+Space opens search from anywhere", wait.until(lambda: island.shows_tab("search")))
    if listed[0]:
        search(t, "feature probe")
        desk.key("Return")
        t.check("an application is found and started", opened(app, lambda a: a == "probe-app-started"), app.opened())
    else:
        t.skip("starting an application", "this desktop lists no installed apps")
    search(t, "quarterly-probe")
    desk.key("Return")
    document = app.home / f"Documents/quarterly-probe{desk.document_suffix}"
    t.check("a file is found and opened", opened(app, lambda a: Path(a) == document), app.opened())
    for sum_, answer in (("12*(3+4)", b"84"), ("200+10%", b"220"), ("2^10", b"1024")):
        desk.copy("before")
        search(t, sum_)
        desk.key("Return")
        t.check(f"{sum_} is worked out and copied", wait.until(lambda: desk.clipboard() == answer), desk.clipboard())


def links(t):
    desk = t.desk
    app = t.app()
    search(t, "example.com/page")
    desk.key("Return")
    t.check("a link is opened", opened(app, lambda a: a == "https://example.com/page"), app.opened())
    search(t, "island language")
    desk.key("Return")
    t.check("anything else searches the web",
            opened(app, lambda a: a.startswith("https://www.google.com/search") and "island" in a), app.opened())
    other = t.app({"search_engine": "duckduckgo"})
    search(t, "island language")
    desk.key("Return")
    t.check("the chosen search engine is used", opened(other, lambda a: "duckduckgo.com" in a), other.opened())


def keys(t):
    """Picking a result, clearing and closing, and asking the agent instead."""
    island, desk = t.island, t.desk
    documents = []

    def prepare(app):
        (app.home / "Documents").mkdir()
        for name in ("alpha-probe", "beta-probe"):
            documents.append(app.home / f"Documents/{name}{desk.document_suffix}")
            documents[-1].write_text(name)

    app = t.app(prepare=prepare)

    def chosen(*presses):
        """What Enter opens once `presses` have picked a result for "probe"."""
        before = len(app.opened())
        search(t, "probe")
        for press in presses:
            press()
        desk.key("Return")
        wait.until(lambda: len(app.opened()) > before)
        return Path(app.opened()[-1]) if len(app.opened()) > before else None

    first = chosen()
    second = chosen(lambda: desk.key("Down"))
    t.check("Up and Down pick a result",
            first in documents and second in documents and first != second, (first, second))
    before = len(app.opened())
    search(t, "probe")
    island.click("search-result-2")
    t.check("and a click opens one", wait.until(lambda: app.opened()[before:] == [str(second)]), app.opened()[before:])

    island.close()
    desk.key("ctrl+alt+space")
    wait.until(lambda: island.shows_tab("search"))
    empty = island.still(-190, 90, 190, 300)
    desk.type("probe")
    wait.settle(1.2)
    typed = island.region(-190, 90, 190, 300)
    desk.key("Escape")
    cleared = wait.until(lambda: island.region(-190, 90, 190, 300) == empty)
    open_still = island.is_open()
    desk.key("Escape")
    t.check("Escape clears the search, then closes the island",
            typed != empty and cleared and open_still and wait.until(lambda: not island.is_open()),
            (typed != empty, cleared, open_still, island.is_open()))

    search(t, "? what is a tide")
    desk.key("Return")
    t.check("? asks the agent", app.prompted("what is a tide"), app.prompts())
    search(t, "explain this")
    desk.key("ctrl+Return")
    t.check("and so does Ctrl+Enter", app.prompted("explain this"), app.prompts())
    t.change("Agent", "agent-in-search")
    search(t, "? nothing to ask")
    desk.key("Return")
    wait.settle(2.0)
    t.check("asking from search can be turned off",
            app.setting("agent_in_search") is False and not any("nothing to ask" in text for text, _ in app.prompts()),
            app.prompts())


def options(t):
    """How many results are shown, and with what."""
    island = t.island

    def prepare(app):
        (app.home / "Documents").mkdir()
        for number in range(1, 9):
            (app.home / f"Documents/probe-{number}{t.desk.document_suffix}").write_text("probe")
        png.solid(app.home / "Documents/swatch-picture.png", GREEN, 60, 60)

    app = t.app({"agent_in_search": False}, prepare=prepare)

    def shown(query, box):
        search(t, query)
        return island.region(*box)

    t.change("Search", *["results-fewer"] * 3)
    fewest = lit(shown("probe", FOURTH_ROW))
    t.change("Search", *["results-more"] * 5)
    most = lit(shown("probe", FOURTH_ROW))
    t.check("from three to eight results", (app.setting("search_max"), fewest) == (8, 0) and most > 0,
            (app.setting("search_max"), fewest, most))

    # Row 1 is the picture, which shows as its own thumbnail.
    green = lambda: sum(all(abs(a - b) <= 24 for a, b in zip(pixel, GREEN))
                        for pixel in island.region(-200, 105, -120, 137))
    search(t, "swatch-picture")
    with_icon = wait.until(lambda: green() > 100)
    detailed = lit(island.region(*FIRST_ROW))
    t.change("Search", "search-subtitles")
    plain = lit(shown("swatch-picture", FIRST_ROW))
    t.check("file paths can be left off", app.setting("search_subtitles") is False and plain < detailed,
            (detailed, plain))
    t.change("Search", "search-icons")
    search(t, "swatch-picture")
    wait.settle(1.0)
    t.check("and pictures of files", with_icon and green() == 0 and app.setting("search_icons") is False,
            (with_icon, green()))


def sources(t):
    """Each source can be left out, and the web search engine chosen."""
    desk = t.desk
    listed = []

    def prepare(app):
        (app.home / "Documents").mkdir()
        (app.home / f"Documents/quarterly-probe{desk.document_suffix}").write_text("report")
        listed.append(desk.add_application(app, "Feature Probe", "probe-app-started"))

    app = t.app({"agent_in_search": False}, prepare=prepare)

    def entered(query):
        before = len(app.opened())
        search(t, query)
        desk.key("Return")
        wait.until(lambda: len(app.opened()) > before, timeout=3)
        return app.opened()[before:]

    for engine, host in (("brave", "search.brave.com/search"), ("perplexity", "perplexity.ai/search")):
        t.change("Search", f"engine-{engine}")
        got = entered("island language")
        t.check(f"searching the web with {engine}", len(got) == 1 and host in got[0], got)
    t.change("Search", "search-apps", "search-files")
    web = [entered(query) for query in ("feature probe", "quarterly-probe")]
    t.check("apps and files can be left out of the search",
            all(len(got) == 1 and "perplexity.ai" in got[0] for got in web), web)
    t.change("Search", "search-web")
    got = entered("nothing at all")
    t.check("and so can the web", not got and app.setting("search_web_on") is False, got)
