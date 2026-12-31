"""A system tray (StatusNotifierWatcher and host), standing in for the desktop's.

In the folder $SONA_TEST_DIR it writes the labels of the tray icon's menu to tray.json, or null
once the icon goes, and each time tray-click.txt appears it picks the menu entry named there.
"""
import json
import os
from pathlib import Path

from gi.repository import Gio, GLib

WORK = Path(os.environ["SONA_TEST_DIR"])
WATCHER = "org.kde.StatusNotifierWatcher"
MENU = "com.canonical.dbusmenu"
INTERFACE = f"""<node><interface name='{WATCHER}'>
<method name='RegisterStatusNotifierItem'><arg type='s' direction='in'/></method>
<property name='IsStatusNotifierHostRegistered' type='b' access='read'/>
<property name='ProtocolVersion' type='i' access='read'/>
</interface></node>"""

bus = Gio.bus_get_sync(Gio.BusType.SESSION)
item = {}


def call(path, interface, method, arguments):
    return bus.call_sync(item["name"], path, interface, method, arguments, None, 0, 5000, None)


def menu():
    """The entries of the icon's menu, as (id, label)."""
    _, root = call(item["menu"], MENU, "GetLayout", GLib.Variant("(iias)", (0, -1, []))).unpack()
    _, _, children = root
    return [(ident, properties["label"]) for ident, properties, _ in children if "label" in properties]


def read_menu():
    properties = call(item["path"], "org.freedesktop.DBus.Properties", "GetAll",
                      GLib.Variant("(s)", ("org.kde.StatusNotifierItem",))).unpack()[0]
    item["menu"] = properties["Menu"]
    (WORK / "tray.json").write_text(json.dumps([label for _, label in menu()]))


def click():
    request = WORK / "tray-click.txt"
    if request.exists() and "menu" in item:
        wanted = request.read_text()
        request.unlink()
        for ident, label in menu():
            if label == wanted:
                call(item["menu"], MENU, "Event",
                     GLib.Variant("(isvu)", (ident, "clicked", GLib.Variant("i", 0), 0)))
    return True


def on_register(_connection, sender, _path, _interface, _method, arguments, invocation):
    service = arguments.unpack()[0]
    item["name"] = sender if service.startswith("/") else service
    item["path"] = service if service.startswith("/") else "/StatusNotifierItem"
    invocation.return_value(None)
    GLib.timeout_add(300, read_menu)  # one-shot: it returns None


def on_owner(_connection, _sender, _path, _interface, _signal, parameters):
    name, _, owner = parameters.unpack()
    if name == item.get("name") and not owner:  # the icon was withdrawn with its name
        (WORK / "tray.json").write_text("null")


def on_property(*arguments):
    return GLib.Variant("b", True) if arguments[4] == "IsStatusNotifierHostRegistered" else GLib.Variant("i", 0)


bus.register_object("/StatusNotifierWatcher", Gio.DBusNodeInfo.new_for_xml(INTERFACE).interfaces[0],
                    on_register, on_property, None)
Gio.bus_own_name_on_connection(bus, WATCHER, Gio.BusNameOwnerFlags.NONE, None, None)
bus.signal_subscribe("org.freedesktop.DBus", "org.freedesktop.DBus", "NameOwnerChanged", "/org/freedesktop/DBus",
                     None, Gio.DBusSignalFlags.NONE, on_owner)
GLib.timeout_add(200, click)
GLib.MainLoop().run()
