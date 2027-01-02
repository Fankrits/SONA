"""A media player's name on the session bus, standing in for a player that is open: SONA runs its
media helper only while there is one. What the player plays comes from the stand-in playerctl."""
from gi.repository import Gio, GLib

Gio.bus_own_name(Gio.BusType.SESSION, "org.mpris.MediaPlayer2.standin", Gio.BusNameOwnerFlags.NONE,
                 None, None, None)
GLib.MainLoop().run()
