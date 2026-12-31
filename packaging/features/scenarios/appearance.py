"""Appearance: what each choice on the Appearance page changes on the island."""
from harness import wait
from harness.music import play_red, red

NAME = "appearance"

# With the music tab open: the background beside the tabs and under the controls, the filled start
# of the seek bar, the play button's disc beside its pause bars, and the closed island's right side.
TOP_OF_BODY, FOOT_OF_BODY = (0, 40), (0, 180)
SEEK, DISC = (-40, 108, -20, 116), (46, 142)
MARK = (46, 4, 90, 28)
CORNER = (-214, 184), (-208, 182)  # at the open island's bottom left
SHADOW = (0, 192)  # just under it


def green(pixel):
    return pixel[1] > 100 and pixel[1] > pixel[0] + 40


def blue(pixel):
    return pixel[2] > 150 and pixel[2] > pixel[0] + 60


def tint(pixel):
    """"red", "green" or "grey": the hue of a dim colour."""
    r, g, b = pixel
    if r > g + 15 and r > b:
        return "red"
    return "green" if g > r + 15 else "grey"


def run(t):
    backgrounds(t)
    outline(t)
    colours(t)
    motion(t)
    reset(t)


def pixel(t, offset):
    dx, y = offset
    return t.desk.pixel(t.island.centre + dx, y)


def count(t, box, test):
    return sum(map(test, t.island.region(*box)))


def music_tab(t):
    t.island.tab("music")
    wait.settle(1.0)


def backgrounds(t):
    app = t.app(prepare=play_red)

    def body():
        music_tab(t)
        return pixel(t, TOP_OF_BODY), pixel(t, FOOT_OF_BODY)

    top, foot = body()
    t.check("the background fades from black into the music's colour",
            sum(top) < sum(foot) and tint(foot) == "red", (top, foot))
    t.change("Appearance", "background-tinted")
    tinted, _ = body()
    t.check("or is tinted all over", tint(tinted) == "red", tinted)
    t.change("Appearance", "tint-most")
    stronger, _ = body()
    t.check("with a stronger tint by the slider", app.setting("tint") == 60 and stronger[0] > tinted[0] + 20,
            (app.setting("tint"), tinted, stronger))
    t.change("Appearance", "background-black")  # last, as it takes the tint slider away
    top, foot = body()
    t.check("or plain black", sum(top) < 10 and sum(foot) < 10, (top, foot))


def outline(t):
    if not t.desk.see_through:
        t.skip("the corners and the shadow", "Wine draws the island's window opaque")
        return
    t.app(prepare=play_red)
    desk = t.desk

    def beside():
        music_tab(t)
        return [desk.shows_desktop(t.island.centre + dx, y) for dx, y in CORNER]

    def under():
        music_tab(t)
        return desk.shows_desktop(t.island.centre + SHADOW[0], SHADOW[1])

    t.check("the island casts a shadow", not under())
    t.change("Appearance", "appearance-shadow")
    t.check("which can be turned off", under())
    regular = beside()
    t.change("Appearance", "corners-sharp")
    sharp = beside()
    t.change("Appearance", "corners-round")
    rounder = beside()
    t.check("its corners are sharp, regular or round",
            (sharp, regular, rounder) == ([False, False], [True, False], [True, True]), (sharp, regular, rounder))


def colours(t):
    app = t.app({"agent_approval": "ask"}, prepare=play_red)

    def controls():
        music_tab(t)
        return count(t, SEEK, red), count(t, SEEK, green), tint(pixel(t, DISC))

    seek_red, seek_green, disc = controls()
    t.check("the controls take the cover's colour", seek_red > 10 and not seek_green and disc == "red",
            (seek_red, seek_green, disc))
    t.change("Appearance", "accent-custom", "accent-green")
    seek_red, seek_green, disc = controls()
    t.check("or a colour of your own", seek_green > 10 and not seek_red and disc == "green",
            (seek_red, seek_green, disc))
    t.change("Appearance", "accent-hue", "accent-strength")
    music_tab(t)
    mixed = app.setting("accent_hue"), app.setting("accent_strength"), count(t, SEEK, blue)
    t.check("or one mixed with the sliders", 200 <= mixed[0] <= 235 and mixed[1] >= 88 and mixed[2] > 10, mixed)
    t.change("Appearance", "accent-green")
    t.change("Appearance", "accent-controls")
    seek_red, seek_green, disc = controls()
    t.check("and the buttons can stay uncoloured", seek_green > 10 and disc == "grey", (seek_green, disc))

    def busy_mark():
        frames = []
        for _ in range(4):
            frames += t.island.region(*MARK)
            wait.settle(0.2)
        return frames

    t.island.tab("agent")
    t.island.click("agent-input")
    t.desk.type("wait for the colours")
    t.desk.key("Return")
    app.prompted("wait for the colours")
    t.island.close()
    wait.settle(0.5)
    with_music = busy_mark()
    t.change("Appearance", "indicator-own")
    own = busy_mark()
    t.check("the agent's mark takes the music's colour, or its own",
            sum(map(red, with_music)) > 0 and not any(map(red, own)) and any(sum(p) > 240 for p in own),
            (sum(map(red, with_music)), sum(map(red, own))))


def motion(t):
    app = t.app()
    island, desk = t.island, t.desk
    opened = []
    for name in ("calm", "snappy", "bouncy", "standard"):
        t.change("Appearance", f"animation-{name}")
        opened.append(app.setting("animation") == name and island.open() and island.close())
    t.check("each animation style is saved, and the island opens with it", all(opened), opened)
    t.change("Appearance", "hover-long")
    desk.move(island.centre, 12)
    wait.settle(0.25)
    early = island.is_open()
    later = wait.until(island.is_open)
    t.check("with a long delay, hovering opens the island only after a moment",
            app.setting("hover") == "long" and not early and later, (app.setting("hover"), early, later))
    island.close()
    t.change("Appearance", "hover-short")
    t.check("or a short one", app.setting("hover") == "short" and island.open(), app.setting("hover"))


def reset(t):
    changed = {"shape": "pill", "hover": "long", "cover_accent": False, "accent_hue": 130, "accent_strength": 80,
               "background": "black", "tint": 60, "accent_controls": False, "shadow": False, "corners": "round",
               "animation": "bouncy", "mark_follows_music": False, "search_engine": "brave"}
    defaults = {"shape": "notch", "hover": "instant", "cover_accent": True, "accent_hue": 210, "accent_strength": 0,
                "background": "fade", "tint": 30, "accent_controls": True, "shadow": True, "corners": "regular",
                "animation": "standard", "mark_follows_music": True, "search_engine": "brave"}
    app = t.app(changed)
    t.change("Appearance", "appearance-reset")
    now = lambda: {key: app.setting(key) for key in defaults}
    t.check("Reset appearance restores how it looks, and nothing else", wait.until(lambda: now() == defaults), now())
