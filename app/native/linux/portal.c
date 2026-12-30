// The desktop portal (xdg-desktop-portal): global shortcuts on Wayland sessions, where only the
// desktop may hand them out, and its file chooser.
#include "linux.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <xkbcommon/xkbcommon.h>

#include "../common/commands.h"
#include "dbus.h"

#define PORTAL "org.freedesktop.portal.Desktop"
#define PORTAL_PATH "/org/freedesktop/portal/desktop"
#define SHORTCUTS "org.freedesktop.portal.GlobalShortcuts"
#define CHOOSER "org.freedesktop.portal.FileChooser"
#define REQUEST "org.freedesktop.portal.Request"
#define BIND_WAIT_MS 1500 // for the app to name all of its shortcuts
#define KEY_CAP 16

typedef struct {
    bool named;
    uint32_t mods;
    char key[KEY_CAP];
    char trigger[64]; // what the desktop bound, in its words
} Shortcut;

static struct {
    bool chooser, shortcuts;
    char sender[128];   // our unique name, as request paths spell it
    char session[256];  // of GlobalShortcuts
    bool bound;
    int bind_timer;
    Shortcut slots[SONA_SLOTS];
    char create_path[320], bind_path[320], chooser_path[320];
    char zone[8];
    int tokens;
} portal = { .bind_timer = -1 };

static const char *const DESCRIPTIONS[SONA_SLOTS] = {
    "Open search",
    "Open agent chat",
    "Send the selected text to the agent",
    "Open clipboard history",
};

static DBusMessage *portal_call(const char *interface, const char *method) {
    return dbus_message_new_method_call(PORTAL, PORTAL_PATH, interface, method);
}

// The version of one of the portal's interfaces; 0 without it.
static uint32_t version_of(const char *interface) {
    DBusMessage *call = dbus_message_new_method_call(PORTAL, PORTAL_PATH, "org.freedesktop.DBus.Properties", "Get");
    if (!call) return 0;
    DBusMessageIter out;
    dbus_message_iter_init_append(call, &out);
    sona_put_string(&out, DBUS_TYPE_STRING, interface);
    sona_put_string(&out, DBUS_TYPE_STRING, "version");
    DBusMessage *reply = sona_dbus_call_now(call, 2000);
    uint32_t version = 0;
    DBusMessageIter in, value;
    if (reply && dbus_message_iter_init(reply, &in) && dbus_message_iter_get_arg_type(&in) == DBUS_TYPE_VARIANT) {
        dbus_message_iter_recurse(&in, &value);
        if (dbus_message_iter_get_arg_type(&value) == DBUS_TYPE_UINT32) {
            dbus_message_iter_get_basic(&value, &version);
        }
    }
    if (reply) dbus_message_unref(reply);
    return version;
}

// Names this process to the portal, which GlobalShortcuts requires of programs that are not
// sandboxed. It has to be the first portal call; older portals do not have it.
static void register_app(void) {
    if (getenv("FLATPAK_ID") || getenv("SNAP")) return;
    DBusMessage *call = portal_call("org.freedesktop.host.portal.Registry", "Register");
    if (!call) return;
    DBusMessageIter out, options;
    dbus_message_iter_init_append(call, &out);
    sona_put_string(&out, DBUS_TYPE_STRING, SONA_APP_ID);
    dbus_message_iter_open_container(&out, DBUS_TYPE_ARRAY, "{sv}", &options);
    dbus_message_iter_close_container(&out, &options);
    DBusMessage *reply = sona_dbus_call_now(call, 2000);
    if (reply) dbus_message_unref(reply);
}

// Where the portal answers a request made with `token`.
static void request_path(const char *token, char *out, size_t cap) {
    snprintf(out, cap, PORTAL_PATH "/request/%s/%s", portal.sender, token);
}

static void new_token(char *out, size_t cap) { snprintf(out, cap, "sona%d", ++portal.tokens); }

// The handle the portal returns for a request; the answer may come on it instead.
static void note_handle(DBusMessage *reply, void *ctx) {
    char *path = ctx;
    DBusMessageIter in;
    if (dbus_message_get_type(reply) != DBUS_MESSAGE_TYPE_METHOD_RETURN) {
        path[0] = '\0';
        return;
    }
    const char *handle = dbus_message_iter_init(reply, &in) ? sona_get_string(&in) : NULL;
    if (handle && strlen(handle) < sizeof portal.create_path) strcpy(path, handle);
}

// ---- Global shortcuts ----

// A trigger as the XDG shortcuts specification writes it, such as `CTRL+ALT+space`.
static void trigger_of(const Shortcut *s, char *out, size_t cap) {
    char name[32] = { 0 };
    uint32_t sym = sona_keysym_of(s->key);
    if (!sym || xkb_keysym_get_name(sym, name, sizeof name) <= 0) {
        out[0] = '\0';
        return;
    }
    snprintf(out, cap, "%s%s%s%s%s", s->mods & SONA_MOD_CMD ? "CTRL+" : "", s->mods & SONA_MOD_OPTION ? "ALT+" : "",
             s->mods & SONA_MOD_SHIFT ? "SHIFT+" : "", s->mods & SONA_MOD_CONTROL ? "LOGO+" : "", name);
}

static void bind(void) {
    if (portal.bound || !*portal.session) return;
    portal.bound = true; // a session can be bound only once
    sona_loop_cancel(portal.bind_timer);
    portal.bind_timer = -1;
    DBusMessage *call = portal_call(SHORTCUTS, "BindShortcuts");
    if (!call) return;
    DBusMessageIter out, list, options;
    dbus_message_iter_init_append(call, &out);
    sona_put_string(&out, DBUS_TYPE_OBJECT_PATH, portal.session);
    dbus_message_iter_open_container(&out, DBUS_TYPE_ARRAY, "(sa{sv})", &list);
    for (int i = 0; i < SONA_SLOTS; i++) {
        Shortcut *s = &portal.slots[i];
        if (!s->key[0]) continue;
        DBusMessageIter entry, properties;
        dbus_message_iter_open_container(&list, DBUS_TYPE_STRUCT, NULL, &entry);
        sona_put_string(&entry, DBUS_TYPE_STRING, sona_slot_word((uint32_t)i + 1));
        dbus_message_iter_open_container(&entry, DBUS_TYPE_ARRAY, "{sv}", &properties);
        sona_put_entry_string(&properties, "description", DBUS_TYPE_STRING, DESCRIPTIONS[i]);
        char trigger[64];
        trigger_of(s, trigger, sizeof trigger);
        if (*trigger) sona_put_entry_string(&properties, "preferred_trigger", DBUS_TYPE_STRING, trigger);
        dbus_message_iter_close_container(&entry, &properties);
        dbus_message_iter_close_container(&list, &entry);
    }
    dbus_message_iter_close_container(&out, &list);
    sona_put_string(&out, DBUS_TYPE_STRING, ""); // no parent window
    char token[32];
    new_token(token, sizeof token);
    request_path(token, portal.bind_path, sizeof portal.bind_path);
    dbus_message_iter_open_container(&out, DBUS_TYPE_ARRAY, "{sv}", &options);
    sona_put_entry_string(&options, "handle_token", DBUS_TYPE_STRING, token);
    dbus_message_iter_close_container(&out, &options);
    sona_dbus_call(call, note_handle, portal.bind_path);
}

static void bind_due(void *ctx) {
    (void)ctx;
    bind();
}

static bool all_named(void) {
    for (int i = 0; i < SONA_SLOTS; i++) {
        if (!portal.slots[i].named) return false;
    }
    return true;
}

static void create_session(void) {
    DBusMessage *call = portal_call(SHORTCUTS, "CreateSession");
    if (!call) return;
    DBusMessageIter out, options;
    dbus_message_iter_init_append(call, &out);
    char token[32];
    new_token(token, sizeof token);
    request_path(token, portal.create_path, sizeof portal.create_path);
    dbus_message_iter_open_container(&out, DBUS_TYPE_ARRAY, "{sv}", &options);
    sona_put_entry_string(&options, "handle_token", DBUS_TYPE_STRING, token);
    sona_put_entry_string(&options, "session_handle_token", DBUS_TYPE_STRING, "sona");
    dbus_message_iter_close_container(&out, &options);
    sona_dbus_call(call, note_handle, portal.create_path);
}

// Takes the trigger of each shortcut from the `a(sa{sv})` a bind or a change reports.
static void note_triggers(DBusMessageIter *array) {
    if (dbus_message_iter_get_arg_type(array) != DBUS_TYPE_ARRAY) return;
    DBusMessageIter list;
    dbus_message_iter_recurse(array, &list);
    for (; dbus_message_iter_get_arg_type(&list) == DBUS_TYPE_STRUCT; dbus_message_iter_next(&list)) {
        DBusMessageIter entry, value;
        dbus_message_iter_recurse(&list, &entry);
        const char *id = sona_get_string(&entry);
        if (!id || !dbus_message_iter_next(&entry) || !sona_dict_find(&entry, "trigger_description", &value)) continue;
        const char *trigger = sona_get_string(&value);
        for (int i = 0; trigger && i < SONA_SLOTS; i++) {
            if (strcmp(id, sona_slot_word((uint32_t)i + 1)) == 0) {
                snprintf(portal.slots[i].trigger, sizeof portal.slots[i].trigger, "%s", trigger);
            }
        }
    }
}

// ---- The file chooser ----

static void take_files(DBusMessageIter *results) {
    DBusMessageIter value, list;
    if (!sona_dict_find(results, "uris", &value) || dbus_message_iter_get_arg_type(&value) != DBUS_TYPE_ARRAY) return;
    dbus_message_iter_recurse(&value, &list);
    char *paths[SONA_MAX_PATHS];
    size_t count = 0;
    for (; count < SONA_MAX_PATHS && dbus_message_iter_get_arg_type(&list) == DBUS_TYPE_STRING;
         dbus_message_iter_next(&list)) {
        const char *uri = sona_get_string(&list);
        char *path = uri ? sona_uri_path(uri, strlen(uri)) : NULL;
        if (path) paths[count++] = path;
    }
    if (count) sona_event_paths("picked", portal.zone, paths, count);
    for (size_t i = 0; i < count; i++) free(paths[i]);
}

bool sona_portal_choose(const char *zone) {
    if (!portal.chooser) return false;
    DBusMessage *call = portal_call(CHOOSER, "OpenFile");
    if (!call) return false;
    snprintf(portal.zone, sizeof portal.zone, "%s", zone);
    DBusMessageIter out, options;
    dbus_message_iter_init_append(call, &out);
    sona_put_string(&out, DBUS_TYPE_STRING, "");
    sona_put_string(&out, DBUS_TYPE_STRING, strcmp(zone, "agent") == 0  ? "Choose files to attach to the chat"
                                            : strcmp(zone, "airdrop") == 0 ? "Choose files to send"
                                                                           : "Choose files for the shelf");
    char token[32];
    new_token(token, sizeof token);
    request_path(token, portal.chooser_path, sizeof portal.chooser_path);
    dbus_message_iter_open_container(&out, DBUS_TYPE_ARRAY, "{sv}", &options);
    sona_put_entry_string(&options, "handle_token", DBUS_TYPE_STRING, token);
    sona_put_entry_bool(&options, "multiple", true);
    dbus_message_iter_close_container(&out, &options);
    sona_dbus_call(call, note_handle, portal.chooser_path);
    return true;
}

// ---- What the portal reports ----

static void response(DBusMessage *message) {
    const char *path = dbus_message_get_path(message);
    DBusMessageIter in;
    if (!path || !dbus_message_iter_init(message, &in) || dbus_message_iter_get_arg_type(&in) != DBUS_TYPE_UINT32) return;
    uint32_t code = 0; // 0 done, 1 cancelled, 2 failed
    dbus_message_iter_get_basic(&in, &code);
    if (!dbus_message_iter_next(&in)) return;
    if (strcmp(path, portal.create_path) == 0) {
        DBusMessageIter value;
        portal.create_path[0] = '\0';
        if (code != 0 || !sona_dict_find(&in, "session_handle", &value)) return;
        // Specified as an object path, though some portals send a string.
        const char *session = sona_get_string(&value);
        if (!session || strlen(session) >= sizeof portal.session) return;
        strcpy(portal.session, session);
        if (all_named()) {
            bind();
        } else {
            portal.bind_timer = sona_loop_timer(BIND_WAIT_MS, bind_due, NULL);
        }
    } else if (strcmp(path, portal.bind_path) == 0) {
        DBusMessageIter value;
        portal.bind_path[0] = '\0';
        if (code != 0 || dbus_message_iter_get_arg_type(&in) != DBUS_TYPE_ARRAY) return;
        if (sona_dict_find(&in, "shortcuts", &value)) note_triggers(&value);
        sona_loop_wake();
    } else if (strcmp(path, portal.chooser_path) == 0) {
        portal.chooser_path[0] = '\0';
        if (code == 0) take_files(&in);
    }
}

static bool handle(DBusMessage *message) {
    if (dbus_message_get_type(message) != DBUS_MESSAGE_TYPE_SIGNAL) return false;
    const char *interface = dbus_message_get_interface(message);
    const char *member = dbus_message_get_member(message);
    if (!interface || !member) return false;
    if (strcmp(interface, REQUEST) == 0 && strcmp(member, "Response") == 0) {
        response(message);
        return true;
    }
    if (strcmp(interface, SHORTCUTS) != 0) return false;
    DBusMessageIter in;
    if (!dbus_message_iter_init(message, &in)) return true;
    const char *session = sona_get_string(&in);
    if (!session || strcmp(session, portal.session) != 0 || !dbus_message_iter_next(&in)) return true;
    if (strcmp(member, "Activated") == 0) {
        const char *id = sona_get_string(&in);
        for (uint32_t slot = 1; id && slot <= SONA_SLOTS; slot++) {
            if (strcmp(id, sona_slot_word(slot)) == 0) sona_event("hotkey", sona_slot_word(slot));
        }
    } else if (strcmp(member, "ShortcutsChanged") == 0) {
        note_triggers(&in);
        sona_loop_wake();
    }
    return true;
}

bool sona_portal_shortcuts(void) { return portal.shortcuts; }

const char *sona_portal_trigger(uint32_t slot) {
    if (slot < 1 || slot > SONA_SLOTS || !portal.slots[slot - 1].trigger[0]) return NULL;
    return portal.slots[slot - 1].trigger;
}

void sona_portal_prefer(uint32_t slot, uint32_t mods, const char *key) {
    if (!portal.shortcuts || slot < 1 || slot > SONA_SLOTS) return;
    Shortcut *s = &portal.slots[slot - 1];
    s->named = true;
    s->mods = mods;
    snprintf(s->key, sizeof s->key, "%s", key);
    if (*portal.session && all_named()) bind();
}

void sona_portal_init(void) {
    if (!sona_dbus_open()) return;
    const char *name = sona_dbus_name();
    if (!name) return;
    // ":1.42" is "1_42" in a request path.
    snprintf(portal.sender, sizeof portal.sender, "%s", name + (*name == ':'));
    for (char *p = portal.sender; *p; p++) {
        if (*p == '.') *p = '_';
    }
    sona_dbus_handle(handle);
    sona_dbus_match("type='signal',sender='" PORTAL "',interface='" REQUEST "',member='Response'");
    sona_dbus_match("type='signal',sender='" PORTAL "',interface='" SHORTCUTS "'");
    register_app();
    portal.chooser = version_of(CHOOSER) > 0;
    // X11 sessions grab their shortcuts themselves (hotkeys.c).
    if ((sona_x.wayland || !sona_x.conn) && version_of(SHORTCUTS) > 0) {
        portal.shortcuts = true;
        create_session();
    }
}
