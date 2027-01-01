// The menu in the system tray, as a StatusNotifierItem with a com.canonical.dbusmenu menu: KDE,
// Cinnamon, XFCE and Budgie show it, and GNOME with the AppIndicator extension (on by default in
// Ubuntu). It is the counterpart of the macOS menu bar item.
#include "linux.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "../common/menu.h"
#include "dbus.h"

#define ITEM_PATH "/StatusNotifierItem"
#define MENU_PATH "/MenuBar"
#define ITEM_IFACE "org.kde.StatusNotifierItem"
#define MENU_IFACE "com.canonical.dbusmenu"
#define WATCHER "org.kde.StatusNotifierWatcher"
#define PROPERTIES "org.freedesktop.DBus.Properties"

static struct {
    uint32_t flags;
    bool registered;
    uint32_t revision;
    char name[64];
    SonaMenuItem items[SONA_MENU_CAP];
    int count;
    uint8_t *pixels; // ARGB in network byte order, as the protocol takes it
    int32_t size;
} tray;

static const SonaMenuItem *item_of(int32_t id) {
    for (int i = 0; i < tray.count; i++) {
        if (tray.items[i].id == id) return &tray.items[i];
    }
    return NULL;
}

// ---- The menu ----

static void put_item_properties(DBusMessageIter *dict, const SonaMenuItem *item) {
    if (!item) { // the root
        sona_put_entry_string(dict, "children-display", DBUS_TYPE_STRING, "submenu");
    } else if (!item->label) {
        sona_put_entry_string(dict, "type", DBUS_TYPE_STRING, "separator");
    } else {
        sona_put_entry_string(dict, "label", DBUS_TYPE_STRING, item->label);
        if (!item->enabled) sona_put_entry_bool(dict, "enabled", false);
    }
}

// (ia{sv}av): a node with its properties and, for the root, the items as its children.
static void put_node(DBusMessageIter *at, const SonaMenuItem *item) {
    DBusMessageIter node, properties, children;
    dbus_message_iter_open_container(at, DBUS_TYPE_STRUCT, NULL, &node);
    sona_put_i32(&node, item ? item->id : 0);
    dbus_message_iter_open_container(&node, DBUS_TYPE_ARRAY, "{sv}", &properties);
    put_item_properties(&properties, item);
    dbus_message_iter_close_container(&node, &properties);
    dbus_message_iter_open_container(&node, DBUS_TYPE_ARRAY, "v", &children);
    for (int i = 0; !item && i < tray.count; i++) {
        DBusMessageIter child;
        dbus_message_iter_open_container(&children, DBUS_TYPE_VARIANT, "(ia{sv}av)", &child);
        put_node(&child, &tray.items[i]);
        dbus_message_iter_close_container(&children, &child);
    }
    dbus_message_iter_close_container(&node, &children);
    dbus_message_iter_close_container(at, &node);
}

static void get_layout(DBusMessage *call, DBusMessage *reply) {
    DBusMessageIter in, out;
    int32_t parent = 0;
    if (dbus_message_iter_init(call, &in) && dbus_message_iter_get_arg_type(&in) == DBUS_TYPE_INT32) {
        dbus_message_iter_get_basic(&in, &parent);
    }
    dbus_message_iter_init_append(reply, &out);
    sona_put_u32(&out, tray.revision);
    put_node(&out, parent ? item_of(parent) : NULL);
}

static void put_properties_of(DBusMessageIter *array, int32_t id) {
    const SonaMenuItem *item = id ? item_of(id) : NULL;
    if (id && !item) return;
    DBusMessageIter entry, properties;
    dbus_message_iter_open_container(array, DBUS_TYPE_STRUCT, NULL, &entry);
    sona_put_i32(&entry, id);
    dbus_message_iter_open_container(&entry, DBUS_TYPE_ARRAY, "{sv}", &properties);
    put_item_properties(&properties, item);
    dbus_message_iter_close_container(&entry, &properties);
    dbus_message_iter_close_container(array, &entry);
}

static void get_group_properties(DBusMessage *call, DBusMessage *reply) {
    DBusMessageIter in, ids, out, array;
    dbus_message_iter_init_append(reply, &out);
    dbus_message_iter_open_container(&out, DBUS_TYPE_ARRAY, "(ia{sv})", &array);
    int asked = 0;
    if (dbus_message_iter_init(call, &in) && dbus_message_iter_get_arg_type(&in) == DBUS_TYPE_ARRAY) {
        dbus_message_iter_recurse(&in, &ids);
        for (; dbus_message_iter_get_arg_type(&ids) == DBUS_TYPE_INT32; dbus_message_iter_next(&ids)) {
            int32_t id;
            dbus_message_iter_get_basic(&ids, &id);
            put_properties_of(&array, id);
            asked++;
        }
    }
    if (!asked) { // no ids means every item
        put_properties_of(&array, 0);
        for (int i = 0; i < tray.count; i++) put_properties_of(&array, tray.items[i].id);
    }
    dbus_message_iter_close_container(&out, &array);
}

static void clicked(int32_t id) {
    const SonaMenuItem *item = item_of(id);
    if (item && item->word && item->enabled) sona_event("menu", item->word);
}

// Event(i id, s what, v data, u time), alone or one of EventGroup's a(isvu).
static void event_at(DBusMessageIter *at) {
    if (dbus_message_iter_get_arg_type(at) != DBUS_TYPE_INT32) return;
    int32_t id;
    dbus_message_iter_get_basic(at, &id);
    if (!dbus_message_iter_next(at)) return;
    const char *what = sona_get_string(at);
    if (what && strcmp(what, "clicked") == 0) clicked(id);
}

static void take_events(DBusMessage *call, bool group) {
    DBusMessageIter in, list, one;
    if (!dbus_message_iter_init(call, &in)) return;
    if (!group) {
        event_at(&in);
        return;
    }
    if (dbus_message_iter_get_arg_type(&in) != DBUS_TYPE_ARRAY) return;
    dbus_message_iter_recurse(&in, &list);
    for (; dbus_message_iter_get_arg_type(&list) == DBUS_TYPE_STRUCT; dbus_message_iter_next(&list)) {
        dbus_message_iter_recurse(&list, &one);
        event_at(&one);
    }
}

static void empty_int_array(DBusMessageIter *out) {
    DBusMessageIter array;
    dbus_message_iter_open_container(out, DBUS_TYPE_ARRAY, "i", &array);
    dbus_message_iter_close_container(out, &array);
}

// ---- The item's properties ----

static void put_pixmaps(DBusMessageIter *at, bool with) {
    DBusMessageIter array;
    dbus_message_iter_open_container(at, DBUS_TYPE_ARRAY, "(iiay)", &array);
    if (with && tray.pixels) {
        DBusMessageIter entry, bytes;
        dbus_message_iter_open_container(&array, DBUS_TYPE_STRUCT, NULL, &entry);
        sona_put_i32(&entry, tray.size);
        sona_put_i32(&entry, tray.size);
        dbus_message_iter_open_container(&entry, DBUS_TYPE_ARRAY, "y", &bytes);
        const uint8_t *data = tray.pixels;
        dbus_message_iter_append_fixed_array(&bytes, DBUS_TYPE_BYTE, &data, tray.size * tray.size * 4);
        dbus_message_iter_close_container(&entry, &bytes);
        dbus_message_iter_close_container(&array, &entry);
    }
    dbus_message_iter_close_container(at, &array);
}

static const char *const ITEM_PROPERTIES[] = {
    "Category", "Id", "Title", "Status", "WindowId", "IconThemePath", "IconName", "IconPixmap",
    "OverlayIconName", "OverlayIconPixmap", "AttentionIconName", "AttentionIconPixmap",
    "AttentionMovieName", "ToolTip", "ItemIsMenu", "Menu",
};
static const char *const MENU_PROPERTIES[] = { "Version", "TextDirection", "Status", "IconThemePath" };

static void put_tooltip(DBusMessageIter *at) {
    DBusMessageIter variant, tip;
    dbus_message_iter_open_container(at, DBUS_TYPE_VARIANT, "(sa(iiay)ss)", &variant);
    dbus_message_iter_open_container(&variant, DBUS_TYPE_STRUCT, NULL, &tip);
    sona_put_string(&tip, DBUS_TYPE_STRING, "");
    put_pixmaps(&tip, false);
    sona_put_string(&tip, DBUS_TYPE_STRING, "SONA");
    sona_put_string(&tip, DBUS_TYPE_STRING, "");
    dbus_message_iter_close_container(&variant, &tip);
    dbus_message_iter_close_container(at, &variant);
}

// Appends the property as a variant; false for one that does not exist.
static bool put_property(DBusMessageIter *at, bool menu, const char *name) {
    DBusMessageIter variant, array;
    if (menu) {
        if (strcmp(name, "Version") == 0) sona_put_variant_u32(at, 3);
        else if (strcmp(name, "TextDirection") == 0) sona_put_variant_string(at, DBUS_TYPE_STRING, "ltr");
        else if (strcmp(name, "Status") == 0) sona_put_variant_string(at, DBUS_TYPE_STRING, "normal");
        else if (strcmp(name, "IconThemePath") == 0) {
            dbus_message_iter_open_container(at, DBUS_TYPE_VARIANT, "as", &variant);
            dbus_message_iter_open_container(&variant, DBUS_TYPE_ARRAY, "s", &array);
            dbus_message_iter_close_container(&variant, &array);
            dbus_message_iter_close_container(at, &variant);
        } else return false;
        return true;
    }
    if (strcmp(name, "Category") == 0) sona_put_variant_string(at, DBUS_TYPE_STRING, "ApplicationStatus");
    else if (strcmp(name, "Id") == 0) sona_put_variant_string(at, DBUS_TYPE_STRING, "sona");
    else if (strcmp(name, "Title") == 0) sona_put_variant_string(at, DBUS_TYPE_STRING, "SONA");
    else if (strcmp(name, "Status") == 0) sona_put_variant_string(at, DBUS_TYPE_STRING, "Active");
    else if (strcmp(name, "IconName") == 0) sona_put_variant_string(at, DBUS_TYPE_STRING, tray.pixels ? "" : "sona");
    else if (strcmp(name, "Menu") == 0) sona_put_variant_string(at, DBUS_TYPE_OBJECT_PATH, MENU_PATH);
    else if (strcmp(name, "ItemIsMenu") == 0) sona_put_variant_bool(at, true);
    else if (strcmp(name, "ToolTip") == 0) put_tooltip(at);
    else if (strcmp(name, "WindowId") == 0) {
        dbus_message_iter_open_container(at, DBUS_TYPE_VARIANT, "i", &variant);
        sona_put_i32(&variant, 0);
        dbus_message_iter_close_container(at, &variant);
    } else if (strstr(name, "Pixmap")) {
        dbus_message_iter_open_container(at, DBUS_TYPE_VARIANT, "a(iiay)", &variant);
        put_pixmaps(&variant, strcmp(name, "IconPixmap") == 0);
        dbus_message_iter_close_container(at, &variant);
    } else if (strcmp(name, "OverlayIconName") == 0 || strcmp(name, "AttentionIconName") == 0 ||
               strcmp(name, "AttentionMovieName") == 0 || strcmp(name, "IconThemePath") == 0) {
        sona_put_variant_string(at, DBUS_TYPE_STRING, "");
    } else return false;
    return true;
}

static DBusMessage *properties_call(DBusMessage *call, const char *member, bool menu) {
    DBusMessageIter in, out;
    if (!dbus_message_iter_init(call, &in)) return NULL;
    DBusMessage *reply = dbus_message_new_method_return(call);
    dbus_message_iter_init_append(reply, &out);
    if (strcmp(member, "Get") == 0) {
        const char *name = dbus_message_iter_next(&in) ? sona_get_string(&in) : NULL;
        if (name && put_property(&out, menu, name)) return reply;
    } else if (strcmp(member, "GetAll") == 0) {
        DBusMessageIter dict;
        dbus_message_iter_open_container(&out, DBUS_TYPE_ARRAY, "{sv}", &dict);
        const char *const *names = menu ? MENU_PROPERTIES : ITEM_PROPERTIES;
        size_t count = menu ? sizeof MENU_PROPERTIES / sizeof *MENU_PROPERTIES
                            : sizeof ITEM_PROPERTIES / sizeof *ITEM_PROPERTIES;
        for (size_t i = 0; i < count; i++) {
            DBusMessageIter entry;
            dbus_message_iter_open_container(&dict, DBUS_TYPE_DICT_ENTRY, NULL, &entry);
            sona_put_string(&entry, DBUS_TYPE_STRING, names[i]);
            put_property(&entry, menu, names[i]);
            dbus_message_iter_close_container(&dict, &entry);
        }
        dbus_message_iter_close_container(&out, &dict);
        return reply;
    }
    dbus_message_unref(reply);
    return NULL;
}

static const char ITEM_XML[] =
    "<node><interface name='org.kde.StatusNotifierItem'>"
    "<property name='Category' type='s' access='read'/><property name='Id' type='s' access='read'/>"
    "<property name='Title' type='s' access='read'/><property name='Status' type='s' access='read'/>"
    "<property name='WindowId' type='i' access='read'/><property name='IconThemePath' type='s' access='read'/>"
    "<property name='IconName' type='s' access='read'/><property name='IconPixmap' type='a(iiay)' access='read'/>"
    "<property name='OverlayIconName' type='s' access='read'/><property name='OverlayIconPixmap' type='a(iiay)' access='read'/>"
    "<property name='AttentionIconName' type='s' access='read'/><property name='AttentionIconPixmap' type='a(iiay)' access='read'/>"
    "<property name='AttentionMovieName' type='s' access='read'/><property name='ToolTip' type='(sa(iiay)ss)' access='read'/>"
    "<property name='ItemIsMenu' type='b' access='read'/><property name='Menu' type='o' access='read'/>"
    "<method name='ContextMenu'><arg type='i' direction='in'/><arg type='i' direction='in'/></method>"
    "<method name='Activate'><arg type='i' direction='in'/><arg type='i' direction='in'/></method>"
    "<method name='SecondaryActivate'><arg type='i' direction='in'/><arg type='i' direction='in'/></method>"
    "<method name='Scroll'><arg type='i' direction='in'/><arg type='s' direction='in'/></method>"
    "<signal name='NewIcon'/><signal name='NewStatus'><arg type='s'/></signal></interface></node>";

static const char MENU_XML[] =
    "<node><interface name='com.canonical.dbusmenu'>"
    "<property name='Version' type='u' access='read'/><property name='TextDirection' type='s' access='read'/>"
    "<property name='Status' type='s' access='read'/><property name='IconThemePath' type='as' access='read'/>"
    "<method name='GetLayout'><arg type='i' direction='in'/><arg type='i' direction='in'/><arg type='as' direction='in'/>"
    "<arg type='u' direction='out'/><arg type='(ia{sv}av)' direction='out'/></method>"
    "<method name='GetGroupProperties'><arg type='ai' direction='in'/><arg type='as' direction='in'/>"
    "<arg type='a(ia{sv})' direction='out'/></method>"
    "<method name='GetProperty'><arg type='i' direction='in'/><arg type='s' direction='in'/><arg type='v' direction='out'/></method>"
    "<method name='Event'><arg type='i' direction='in'/><arg type='s' direction='in'/><arg type='v' direction='in'/>"
    "<arg type='u' direction='in'/></method>"
    "<method name='EventGroup'><arg type='a(isvu)' direction='in'/><arg type='ai' direction='out'/></method>"
    "<method name='AboutToShow'><arg type='i' direction='in'/><arg type='b' direction='out'/></method>"
    "<method name='AboutToShowGroup'><arg type='ai' direction='in'/><arg type='ai' direction='out'/>"
    "<arg type='ai' direction='out'/></method>"
    "<signal name='LayoutUpdated'><arg type='u'/><arg type='i'/></signal></interface></node>";

static DBusMessage *menu_call(DBusMessage *call, const char *member) {
    DBusMessage *reply = dbus_message_new_method_return(call);
    DBusMessageIter out;
    if (strcmp(member, "GetLayout") == 0) {
        get_layout(call, reply);
    } else if (strcmp(member, "GetGroupProperties") == 0) {
        get_group_properties(call, reply);
    } else if (strcmp(member, "GetProperty") == 0) {
        DBusMessageIter in;
        int32_t id = 0;
        if (dbus_message_iter_init(call, &in)) dbus_message_iter_get_basic(&in, &id);
        const char *name = dbus_message_iter_next(&in) ? sona_get_string(&in) : NULL;
        const SonaMenuItem *item = item_of(id);
        dbus_message_iter_init_append(reply, &out);
        if (name && strcmp(name, "enabled") == 0) sona_put_variant_bool(&out, !item || item->enabled);
        else sona_put_variant_string(&out, DBUS_TYPE_STRING, item && item->label ? item->label : "");
    } else if (strcmp(member, "Event") == 0) {
        take_events(call, false);
    } else if (strcmp(member, "EventGroup") == 0) {
        take_events(call, true);
        dbus_message_iter_init_append(reply, &out);
        empty_int_array(&out);
    } else if (strcmp(member, "AboutToShow") == 0) {
        dbus_message_iter_init_append(reply, &out);
        sona_put_bool(&out, false);
    } else if (strcmp(member, "AboutToShowGroup") == 0) {
        dbus_message_iter_init_append(reply, &out);
        empty_int_array(&out);
        empty_int_array(&out);
    } else {
        dbus_message_unref(reply);
        return NULL;
    }
    return reply;
}

static void register_with_watcher(void) {
    DBusMessage *call = dbus_message_new_method_call(WATCHER, "/StatusNotifierWatcher", WATCHER,
                                                     "RegisterStatusNotifierItem");
    if (!call) return;
    DBusMessageIter out;
    dbus_message_iter_init_append(call, &out);
    sona_put_string(&out, DBUS_TYPE_STRING, tray.name);
    sona_dbus_send(call);
}

// RequestName or ReleaseName of the item's bus name.
static void name_call(const char *method, bool with_flags) {
    DBusMessage *call = dbus_message_new_method_call("org.freedesktop.DBus", "/org/freedesktop/DBus",
                                                     "org.freedesktop.DBus", method);
    if (!call) return;
    DBusMessageIter out;
    dbus_message_iter_init_append(call, &out);
    sona_put_string(&out, DBUS_TYPE_STRING, tray.name);
    if (with_flags) sona_put_u32(&out, DBUS_NAME_FLAG_DO_NOT_QUEUE);
    sona_dbus_send(call);
}

static bool handle(DBusMessage *message) {
    int type = dbus_message_get_type(message);
    const char *member = dbus_message_get_member(message);
    const char *interface = dbus_message_get_interface(message);
    if (!member) return false;
    if (type == DBUS_MESSAGE_TYPE_SIGNAL && strcmp(member, "NameOwnerChanged") == 0) {
        // A new tray host, such as after the panel restarts.
        DBusMessageIter in;
        const char *name = NULL, *owner = NULL;
        if (dbus_message_iter_init(message, &in)) {
            name = sona_get_string(&in);
            if (dbus_message_iter_next(&in) && dbus_message_iter_next(&in)) owner = sona_get_string(&in);
        }
        if (name && strcmp(name, WATCHER) == 0 && owner && *owner && tray.registered) register_with_watcher();
        return false;
    }
    const char *path = dbus_message_get_path(message);
    if (type != DBUS_MESSAGE_TYPE_METHOD_CALL || !path) return false;
    bool menu = strcmp(path, MENU_PATH) == 0;
    if (!menu && strcmp(path, ITEM_PATH) != 0) return false;
    DBusMessage *reply = NULL;
    if (interface && strcmp(interface, "org.freedesktop.DBus.Introspectable") == 0) {
        reply = dbus_message_new_method_return(message);
        DBusMessageIter out;
        dbus_message_iter_init_append(reply, &out);
        sona_put_string(&out, DBUS_TYPE_STRING, menu ? MENU_XML : ITEM_XML);
    } else if (interface && strcmp(interface, PROPERTIES) == 0) {
        reply = properties_call(message, member, menu);
    } else if (menu && (!interface || strcmp(interface, MENU_IFACE) == 0)) {
        reply = menu_call(message, member);
    } else if (!menu && (!interface || strcmp(interface, ITEM_IFACE) == 0) &&
               (strcmp(member, "Activate") == 0 || strcmp(member, "SecondaryActivate") == 0 ||
                strcmp(member, "ContextMenu") == 0 || strcmp(member, "Scroll") == 0 ||
                strcmp(member, "ProvideXdgActivationToken") == 0)) {
        reply = dbus_message_new_method_return(message);
    }
    if (!reply) return false;
    sona_dbus_send(reply);
    return true;
}

static void emit_layout_updated(void) {
    DBusMessage *signal = dbus_message_new_signal(MENU_PATH, MENU_IFACE, "LayoutUpdated");
    if (!signal) return;
    DBusMessageIter out;
    dbus_message_iter_init_append(signal, &out);
    sona_put_u32(&out, tray.revision);
    sona_put_i32(&out, 0);
    sona_dbus_send(signal);
}

void sona_tray_init(void) {
    if (!sona_dbus_open()) return;
    sona_dbus_handle(handle);
    sona_dbus_match("type='signal',sender='org.freedesktop.DBus',interface='org.freedesktop.DBus',"
                    "member='NameOwnerChanged',arg0='" WATCHER "'");
    snprintf(tray.name, sizeof tray.name, "org.kde.StatusNotifierItem-%d-1", (int)getpid());
}

void sona_menu(uint32_t flags) {
    if (!tray.name[0] || !sona_dbus_open()) return;
    bool show = (flags & SONA_MENU_ON) != 0;
    if (show == tray.registered && flags == tray.flags) return;
    tray.flags = flags;
    tray.count = sona_menu_items(flags, tray.items);
    tray.revision++;
    if (show && !tray.registered) {
        name_call("RequestName", true);
        register_with_watcher();
        tray.registered = true;
    } else if (!show && tray.registered) {
        name_call("ReleaseName", false); // the host drops the item with its name
        tray.registered = false;
    } else if (show) {
        emit_layout_updated();
    }
}

void sona_set_tray_icon(const uint8_t *rgba, size_t len, uint32_t size) {
    if (!size || size > 256 || len != (size_t)size * size * 4) return;
    uint8_t *argb = malloc(len);
    if (!argb) return;
    for (size_t i = 0; i < len; i += 4) {
        argb[i] = rgba[i + 3];
        argb[i + 1] = rgba[i];
        argb[i + 2] = rgba[i + 1];
        argb[i + 3] = rgba[i + 2];
    }
    free(tray.pixels);
    tray.pixels = argb;
    tray.size = (int32_t)size;
    if (tray.registered) sona_dbus_send(dbus_message_new_signal(ITEM_PATH, ITEM_IFACE, "NewIcon"));
}
