"""Music: what a player reports on the island, and what the controls ask of the player."""
import sys

from harness import png, wait
from harness.music import RED, is_colour, play_red, red, track

NAME = "music"

GREEN = (16, 190, 64)


def run(t):
    island = t.island
    app = t.app()
    cover = png.solid(app.work / "local.png", RED)
    png.solid(app.work / "cover.png", GREEN)  # what the web serves

    art = lambda: island.pixel("closed-art")
    t.check("with nothing playing the closed island shows no cover", not is_colour(art(), RED))
    if t.desk.watches_players:
        t.check("and no helper runs while no player is open", not t.desk.started_by(app), t.desk.started_by(app))
    app.give("player.json", track(cover.as_uri()))
    t.check("a playing track shows its cover on the closed island", wait.until(lambda: is_colour(art(), RED)),
            art())

    def equalizer():
        frames = []
        for _ in range(3):
            frames.append(island.region(60, 5, 96, 27))
            wait.settle(0.13)
        return frames

    moving = equalizer()
    t.check("beside it an equalizer moves", any(frame != moving[0] for frame in moving[1:]))
    app.give("player.json", track(cover.as_uri(), status="paused"))
    wait.settle(2.5)
    still = equalizer()
    t.check("which rests while the music is paused", all(frame == still[0] for frame in still[1:]))

    app.give("player.json", track(cover.as_uri()))
    t.check("the open island shows the music tab", island.tab("music"))
    t.check("with the cover", wait.until(lambda: is_colour(island.pixel("music-art"), RED)))
    text = lambda: island.region(-30, 70, 170, 100)
    before = island.still(-30, 70, 170, 100)
    app.give("player.json", track(cover.as_uri(), title="Another Song Entirely"))
    t.check("the title follows the track", wait.until(lambda: text() != before))

    island.click("music-play")
    t.check("play/pause asks the player", app.asked("toggle"))
    island.click("music-next")
    t.check("next asks the player", app.asked("next"))
    island.click("music-previous")
    t.check("previous asks the player", app.asked("previous"))
    (start, y), (end, _) = island.point("music-seek-start"), island.point("music-seek-end")
    t.desk.click(start + (end - start) * 3 // 4, y)
    sought = lambda: [made[2] for made in app.player_commands() if made[0] == "seek"]
    t.check("clicking the seek bar seeks there", wait.until(lambda: sought()) and 135 < sought()[-1] < 165,
            sought())

    if t.desk.web_covers:
        app.give("player.json", track("https://example.com/cover.png"))
        island.close()
        t.check("a cover kept on the web is fetched with curl and shown",
                wait.until(lambda: is_colour(art(), GREEN)) and any("-o" in args for args in app.calls("curl")), art())
    else:
        t.skip("a cover kept on the web", "Windows players hand SONA the picture itself")

    t.desk.check_media_helper(t, app)
    if t.desk.watches_players:
        player_quit(t, app, art)

    spotify = t.app({"source": "spotify"})
    spotify.give("player.json", track(""))
    wait.settle(1.5)
    island.tab("music")
    island.click("music-play")
    t.check("choosing Spotify as the source controls only Spotify", spotify.asked("toggle", "spotify"))
    settings_page(t)


def player_quit(t, app, art):
    """The helper, and what it reported, go with the last player and come back with the next."""
    shown = art()
    t.desk.drop_player()
    t.check("when the player quits, its cover and the helper go",
            wait.until(lambda: not is_colour(art(), shown) and not t.desk.started_by(app)),
            (art(), t.desk.started_by(app)))
    app.give("player.json", track((app.work / "local.png").as_uri()))
    t.check("and both come back with the next player", wait.until(lambda: is_colour(art(), RED)), art())


def settings_page(t):
    """The choices on the Media page, made in the window."""
    island, desk = t.island, t.desk
    app = t.app(prepare=play_red)
    art = lambda: island.pixel("closed-art")
    wait.until(lambda: is_colour(art(), RED))

    def corners():
        island.tab("music")
        wait.settle(1.0)
        return [is_colour(desk.pixel(island.centre + dx, y), RED) for dx, y in ((-200, 61), (-193, 68))]

    shapes = [corners()]
    for shape in ("square", "circle"):
        t.change("Media", f"cover-{shape}")
        shapes.append(corners())
    t.check("the cover can be rounded, square or a circle",
            shapes == [[False, True], [True, True], [False, False]] and app.setting("cover_shape") == "circle",
            (shapes, app.setting("cover_shape")))
    t.change("Media", "cover-rounded")

    def closed_equalizer():
        frames = []
        for _ in range(4):
            frames.append(island.region(60, 5, 96, 27))
            wait.settle(0.13)
        return frames, sum(map(red, frames[-1]))

    t.change("Media", "equalizer-animate")
    wait.settle(2.5)
    frames, bars = closed_equalizer()
    t.check("the equalizer can be kept still", bars > 0 and all(frame == frames[0] for frame in frames), bars)
    t.change("Media", "closed-equalizer-show")
    wait.settle(1.0)
    t.check("or left out", closed_equalizer()[1] == 0, closed_equalizer()[1])
    t.change("Media", "closed-art-show")
    wait.settle(1.0)
    t.check("and so can the closed cover", not is_colour(art(), RED) and app.setting("closed_art") is False, art())

    t.change("Media", "source-spotify")
    island.tab("music")
    island.click("music-play")
    t.check("the source picked in Settings is the one controlled",
            app.asked("toggle", "spotify") and app.setting("source") == "spotify", app.setting("source"))
    if sys.platform == "win32":  # Linux has no Apple Music
        t.change("Media", "source-apple")
        island.tab("music")
        island.click("music-play")
        t.check("Apple Music can be picked too", app.asked("toggle", "music") and app.setting("source") == "music",
                app.setting("source"))
    t.change("Media", "source-auto")
    t.check("and Automatic is one click back", wait.until(lambda: app.setting("source") == "auto"),
            app.setting("source"))

    island.open()
    tabs = island.tab_count()
    island.close()
    helpers = desk.started_by(app)
    t.change("Media", "media-show")
    wait.settle(1.0)
    closed = not is_colour(art(), RED)
    island.open()
    t.check("music can be left off the island altogether",
            closed and island.tab_count() == tabs - 1 and app.setting("music") is False, (closed, island.tab_count()))
    name = "and then no helper of it is left running"
    if helpers is None:
        t.skip(name, "processes are only looked at on Linux")
    else:
        t.check(name, helpers and wait.until(lambda: not desk.started_by(app)), (helpers, desk.started_by(app)))
