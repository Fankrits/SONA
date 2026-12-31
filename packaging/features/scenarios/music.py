"""Music: what a player reports on the island, and what the controls ask of the player."""
from harness import png, wait

NAME = "music"

RED, GREEN = (224, 16, 48), (16, 190, 64)
LENGTH = 200_000_000  # microseconds, as MPRIS counts


def is_colour(pixel, colour):
    return all(abs(a - b) <= 24 for a, b in zip(pixel, colour))


def track(art, title="Midnight City", status="playing"):
    return {"status": status, "title": title, "artist": "M83", "position": 30_000_000, "length": LENGTH, "art": art}


def run(t):
    island = t.island
    app = t.app()
    cover = png.solid(app.work / "local.png", RED)
    png.solid(app.work / "cover.png", GREEN)  # what the web serves

    art = lambda: island.pixel("closed-art")
    t.check("with nothing playing the closed island shows no cover", not is_colour(art(), RED))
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

    spotify = t.app({"source": "spotify"})
    spotify.give("player.json", track(""))
    wait.settle(1.5)
    island.tab("music")
    island.click("music-play")
    t.check("choosing Spotify as the source controls only Spotify", spotify.asked("toggle", "spotify"))
