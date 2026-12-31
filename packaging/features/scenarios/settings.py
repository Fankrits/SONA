"""Settings: the window, changes that are saved and take effect, shortcuts, updates and login."""
from harness import wait

NAME = "settings"

WEBSITE = "https://github.com/Fankrits/SONA"
RELEASES = "github.com/Fankrits/SONA/releases"
# The choices the checks elsewhere only move away from, each as (page, control, setting, what it saves).
CHOICES = (
    ("Appearance", "hover-instant", "hover", "instant"),
    ("Appearance", "accent-album", "cover_accent", True),
    ("Appearance", "background-fade", "background", "fade"),
    ("Appearance", "indicator-music", "mark_follows_music", True),
    ("Appearance", "corners-regular", "corners", "regular"),
    ("Agent", "send-draft", "agent_send_source", "clipboard-draft"),
    ("Agent", "send-selection", "agent_send_source", "selection-send"),
    ("Agent", "send-clip", "agent_send_source", "clipboard-send"),
    ("Agent", "permissions-edit", "agent_approval", "accept-edits"),
    ("Agent", "permissions-all", "agent_approval", "auto-allow"),
)


def warned(window, control):
    """Whether Settings says in red, left of the shortcut `control`, why its keys cannot be had."""
    x, y = window.point(control)
    return any(r > 200 and 70 < g < 140 and 70 < b < 135 for r, g, b in window.desk.region(x - 250, y - 8, 180, 16))


def run(t):
    island, desk, window = t.island, t.desk, t.window
    app = t.app()

    def open_settings():
        island.tab("settings")
        return window.wait()

    island.open()
    island.click("tab-settings")
    t.check("the gear opens the Settings window", window.wait())
    window.click("Appearance")
    window.click("appearance-pill")
    t.check("a change is saved", wait.until(lambda: app.setting("shape") == "pill"), app.setting("shape"))
    t.check("and takes effect at once", wait.until(lambda: desk.shows_desktop(island.centre, 1)))
    window.click("appearance-notch")

    window.click("Search")
    window.click("search-show")
    wait.until(lambda: app.setting("search") is False)
    island.close()
    desk.key("ctrl+alt+space")
    wait.settle(1.0)
    t.check("a feature can be turned off", app.setting("search") is False and not island.is_open())
    window.click("search-show")

    window.click("search-shortcut")
    desk.key("ctrl+alt+k")
    t.check("a shortcut is recorded by pressing it",
            wait.until(lambda: app.setting("search_shortcut") == "option-cmd-k"), app.setting("search_shortcut"))
    window.close()
    island.close()
    desk.key("ctrl+alt+space")
    wait.settle(1.0)
    old = island.is_open()
    desk.key("ctrl+alt+k")
    t.check("and the new keys replace the old ones",
            not old and wait.until(lambda: island.shows_tab("search")))
    island.close()

    app.give("release.json", {"tag_name": "v99.0.0"})
    open_settings()
    window.click("About")
    window.click("about-update")
    t.check("Check for Updates asks GitHub for the latest release",
            wait.until(lambda: any("releases/latest" in arg for args in app.calls("curl") for arg in args)))
    wait.settle(2.0)
    if desk.opens_links:
        window.click("about-update")  # the button now offers the download
        t.check("and links to the newer one",
                wait.until(lambda: any(RELEASES in target for target in app.opened())), app.opened())
    else:
        t.skip("the download link", "the harness cannot stand in for the browser here")

    window.click("General")
    if desk.reveals:
        window.click("general-folder")
        t.check("Show in folder reveals where the settings are", desk.revealed(app, app.config))
    else:
        t.skip("Show in folder", "Wine does not open a folder window")
    if desk.is_installed(t.program):
        entry = desk.start_at_login_entry(app.home)
        window.click("general-login")
        t.check("Launch at login adds SONA to what starts with the session", wait.until(entry.exists))
        window.click("general-login")
        t.check("and takes it out again", wait.until(lambda: not entry.exists()))
    else:
        t.skip("launching at login", "offered only by an installed SONA")
    window.click("general-reset")
    t.check("Reset restores the defaults",
            wait.until(lambda: app.setting("search_shortcut") == "option-cmd-space"), app.setting("search_shortcut"))

    release = lambda tag: lambda fresh: fresh.give("release.json", {"tag_name": tag})
    newer = t.app({"check_updates": True}, prepare=release("v99.0.0"))
    t.check("the daily check opens About when a newer release is out", window.wait())
    current = t.app({"check_updates": True}, prepare=release("v0.0.1"))
    asked = wait.until(lambda: current.calls("curl"))
    wait.settle(3.0)
    t.check("and says nothing when up to date", asked and not window.shown())
    shortcuts(t)
    held_elsewhere(t)
    resets(t)
    choices(t)
    general(t)


def shortcuts(t):
    """Recording, turning off and resetting each global shortcut."""
    island, desk, window = t.island, t.desk, t.window
    app = t.app()

    def record(page, control, keys):
        t.settings(page)
        window.click(control)
        desk.key(keys)
        wait.settle(0.8)
        window.close()
        island.close()

    def press(keys):
        desk.key(keys)
        wait.settle(1.0)
        return island.is_open()

    record("Clipboard", "clipboard-shortcut", "Delete")
    off = app.setting("clipboard_shortcut") == "off"
    t.check("Delete turns a shortcut off, and its keys do nothing", off and not press("alt+v"),
            app.setting("clipboard_shortcut"))
    island.close()
    t.change("Clipboard", "clipboard-shortcut-reset")
    t.check("and Reset brings it back", app.setting("clipboard_shortcut") == "option-v"
            and press("alt+v") and island.shows_tab("clipboard"), app.setting("clipboard_shortcut"))
    island.close()

    t.settings("Search")
    window.click("search-shortcut")
    quiet = not warned(window, "search-shortcut")
    desk.key("alt+v")
    said = wait.until(lambda: warned(window, "search-shortcut"))
    window.close()
    island.close()
    taken = app.setting("search_shortcut") != "option-v" and press("alt+v") and island.shows_tab("clipboard")
    island.close()
    t.check("keys another action has are refused", taken and press("ctrl+alt+space") and island.shows_tab("search"),
            app.setting("search_shortcut"))
    island.close()
    t.check("and Settings says why", quiet and said, (quiet, said))

    record("Agent", "agent-shortcut", "Escape")
    kept = app.setting("agent_shortcut") in (None, "option-j")
    t.check("Escape leaves a shortcut as it was", kept and press("alt+j") and island.shows_tab("agent"),
            app.setting("agent_shortcut"))
    island.close()
    record("Agent", "agent-shortcut", "ctrl+alt+g")
    t.check("the Agent shortcut can be changed", app.setting("agent_shortcut") == "option-cmd-g"
            and not press("alt+j") and press("ctrl+alt+g") and island.shows_tab("agent"), app.setting("agent_shortcut"))
    island.close()
    record("Agent", "send-shortcut", "alt+s")
    desk.copy("sent by new keys")
    desk.key("alt+s")
    t.check("and Send to Agent, to Alt with a letter", app.setting("agent_send_shortcut") == "option-s"
            and app.prompted("sent by new keys"), app.setting("agent_send_shortcut"))
    island.close()


def held_elsewhere(t):
    """Keys that another program, or the system, already has."""
    t.stop_apps()  # the one running has them
    with t.desk.holding("alt+v"):
        t.app()
        t.settings("Clipboard")
        said = wait.until(lambda: warned(t.window, "clipboard-shortcut"))
        t.window.close()
        t.island.close()
    t.check("Settings says when another program already has a shortcut's keys", said)


def resets(t):
    """Each Reset button beside a changed shortcut."""
    app = t.app({"search_shortcut": "option-cmd-k", "agent_shortcut": "option-cmd-g",
                 "agent_send_shortcut": "option-s"})
    standard = (("Search", "search-shortcut-reset", "search_shortcut", "option-cmd-space"),
                ("Agent", "agent-shortcut-reset", "agent_shortcut", "option-j"),
                ("Agent", "send-shortcut-reset", "agent_send_shortcut", "option-shift-j"))
    for page, control, key, keys in standard:
        t.change(page, control)
        t.check(f"Reset gives {key} its own keys back", wait.until(lambda: app.setting(key) == keys), app.setting(key))


def choices(t):
    """What can be chosen can be chosen again: the first of each group, and the rest of one."""
    app = t.app({"hover": "long", "cover_accent": False, "background": "tinted", "mark_follows_music": False,
                 "corners": "sharp", "agent_approval": "ask"})
    for page, control, key, value in CHOICES:
        t.change(page, control)
        t.check(f"{key} can be set to {value}", wait.until(lambda: app.setting(key) == value), app.setting(key))


def general(t):
    """Quitting, the tray icon, the website and checking for updates by itself."""
    desk, window = t.desk, t.window
    app = t.app(tray=True)
    if desk.tray_shown(app) is None:
        t.skip("hiding the tray icon", "Wine does not say whether the taskbar has it")
    else:
        shown = wait.until(lambda: desk.tray_shown(app))
        t.change("General", "general-tray")
        hidden = wait.until(lambda: not desk.tray_shown(app))
        t.change("General", "general-tray")
        t.check("Show tray icon hides the icon and brings it back",
                shown and hidden and wait.until(lambda: desk.tray_shown(app)), (shown, hidden))
    t.settings("About")
    if desk.opens_links:
        window.click("about-website")
        t.check("Website opens SONA's page", wait.until(lambda: WEBSITE in app.opened()), app.opened())
    else:
        t.skip("the website link", "the harness cannot stand in for the browser here")
    window.click("about-auto")
    on = wait.until(lambda: app.setting("check_updates") is True)
    window.click("about-auto")
    t.check("checking for updates by itself can be turned on and off",
            on and wait.until(lambda: app.setting("check_updates") is False), app.setting("check_updates"))
    window.click("General")
    window.click("general-quit")
    t.check("the Quit button quits", wait.until(lambda: not app.running()))
