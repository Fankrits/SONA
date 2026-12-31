"""Settings: the window, changes that are saved and take effect, shortcuts, updates and login."""
from harness import wait

NAME = "settings"

RELEASES = "github.com/Fankrits/SONA/releases"


def installed(program):
    """Whether SONA runs from where it was installed: only then does it offer to launch at login."""
    return str(program).startswith(("/usr/", "/opt/")) or str(program).endswith(".AppImage")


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
    window.click("about-update")  # the button now offers the download
    t.check("and links to the newer one", wait.until(
        lambda: any(RELEASES in args[0] for args in app.calls("xdg-open"))), app.calls("xdg-open"))

    window.click("General")
    window.click("general-folder")
    t.check("Show in folder reveals where the settings are", app.called("xdg-open", str(app.config)),
            app.calls("xdg-open"))
    if installed(t.program):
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
