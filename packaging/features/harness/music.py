"""What the stand-in player reports, for the checks that need music playing."""
from . import png

RED = (224, 16, 48)  # the cover
LENGTH = 200_000_000  # microseconds, as MPRIS counts


def is_colour(pixel, colour):
    return all(abs(a - b) <= 24 for a, b in zip(pixel, colour))


def red(pixel):
    """Whether the pixel is clearly red, as what takes the cover's colour is."""
    return pixel[0] > 100 and pixel[0] > pixel[1] + 60 and pixel[0] > pixel[2] + 40


def track(art, title="Midnight City", status="playing"):
    return {"status": status, "title": title, "artist": "M83", "position": 30_000_000, "length": LENGTH, "art": art}


def play_red(app):
    """Has the player play a track with a red cover."""
    app.give("player.json", track(png.solid(app.work / "cover.png", RED).as_uri()))
