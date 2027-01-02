// A small session-bus client over libdbus: calls, replies and our own objects, on the app's loop.
#include "linux.h"

#include <dlfcn.h>
#include <string.h>

#include "dbus.h"

#define SONA_DBUS_DEFINE(result, name, args) result (*name) args;
SONA_DBUS_FUNCTIONS(SONA_DBUS_DEFINE)
#undef SONA_DBUS_DEFINE

#define PENDING_CAP 16
#define HANDLER_CAP 4

typedef struct {
    uint32_t serial;
    SonaReply done;
    void *ctx;
} Pending;

static DBusConnection *bus;
static int bus_fd = -1;
static Pending pending[PENDING_CAP];
static SonaHandler handlers[HANDLER_CAP];

static bool load(void) {
    static int state; // 0 not tried, 1 loaded, -1 missing
    if (state) return state > 0;
    state = -1;
    void *lib = dlopen("libdbus-1.so.3", RTLD_NOW | RTLD_LOCAL);
    if (!lib) return false;
#define SONA_DBUS_LOAD(result, name, args)          \
    *(void **)&name = dlsym(lib, #name);            \
    if (!name) return false;
    SONA_DBUS_FUNCTIONS(SONA_DBUS_LOAD)
#undef SONA_DBUS_LOAD
    state = 1;
    return true;
}

static void route(DBusMessage *message) {
    int type = dbus_message_get_type(message);
    if (type == DBUS_MESSAGE_TYPE_METHOD_RETURN || type == DBUS_MESSAGE_TYPE_ERROR) {
        uint32_t serial = dbus_message_get_reply_serial(message);
        for (int i = 0; i < PENDING_CAP; i++) {
            if (!pending[i].done || pending[i].serial != serial) continue;
            Pending reply = pending[i];
            pending[i].done = NULL;
            reply.done(message, reply.ctx);
            return;
        }
        return;
    }
    for (int i = 0; i < HANDLER_CAP; i++) {
        if (handlers[i] && handlers[i](message)) return;
    }
    if (type == DBUS_MESSAGE_TYPE_METHOD_CALL && !dbus_message_get_no_reply(message)) {
        sona_dbus_send(dbus_message_new_error(message, "org.freedesktop.DBus.Error.UnknownMethod", "unknown"));
    }
}

void sona_dbus_dispatch(void) {
    if (!bus) return;
    dbus_connection_read_write(bus, 0);
    DBusMessage *message;
    while ((message = dbus_connection_pop_message(bus))) {
        route(message);
        dbus_message_unref(message);
    }
    if (!dbus_connection_get_is_connected(bus)) {
        sona_loop_unwatch(bus_fd);
        bus = NULL;
    }
}

static void readable(void *ctx) {
    (void)ctx;
    sona_dbus_dispatch();
}

bool sona_dbus_open(void) {
    if (bus) return true;
    if (!load()) return false;
    DBusError error;
    dbus_error_init(&error);
    bus = dbus_bus_get_private(DBUS_BUS_SESSION, &error);
    dbus_error_free(&error);
    if (!bus) return false;
    dbus_connection_set_exit_on_disconnect(bus, 0);
    if (dbus_connection_get_unix_fd(bus, &bus_fd)) sona_loop_watch(bus_fd, readable, NULL);
    return true;
}

void sona_dbus_handle(SonaHandler handler) {
    for (int i = 0; i < HANDLER_CAP; i++) {
        if (handlers[i] == handler) return;
        if (!handlers[i]) {
            handlers[i] = handler;
            return;
        }
    }
}

void sona_dbus_match(const char *rule) {
    if (!bus) return;
    dbus_bus_add_match(bus, rule, NULL);
    dbus_connection_flush(bus);
}

void sona_dbus_unmatch(const char *rule) {
    if (!bus) return;
    dbus_bus_remove_match(bus, rule, NULL);
    dbus_connection_flush(bus);
}

const char *sona_dbus_name(void) { return bus ? dbus_bus_get_unique_name(bus) : NULL; }

void sona_dbus_send(DBusMessage *message) {
    if (!message) return;
    if (bus) {
        dbus_connection_send(bus, message, NULL);
        dbus_connection_flush(bus);
    }
    dbus_message_unref(message);
}

void sona_dbus_call(DBusMessage *message, SonaReply done, void *ctx) {
    if (!message) return;
    uint32_t serial = 0;
    if (bus && dbus_connection_send(bus, message, &serial)) {
        for (int i = 0; done && i < PENDING_CAP; i++) {
            if (pending[i].done) continue;
            pending[i] = (Pending){ serial, done, ctx };
            break;
        }
        dbus_connection_flush(bus);
    }
    dbus_message_unref(message);
}

DBusMessage *sona_dbus_call_now(DBusMessage *message, int ms) {
    if (!message) return NULL;
    DBusMessage *reply = NULL;
    if (bus) {
        DBusError error;
        dbus_error_init(&error);
        reply = dbus_connection_send_with_reply_and_block(bus, message, ms, &error);
        dbus_error_free(&error);
        sona_loop_wake(); // messages read while waiting are handled on the next turn
    }
    dbus_message_unref(message);
    return reply;
}

void sona_put_string(DBusMessageIter *at, int type, const char *value) {
    dbus_message_iter_append_basic(at, type, &value);
}

void sona_put_u32(DBusMessageIter *at, uint32_t value) {
    dbus_message_iter_append_basic(at, DBUS_TYPE_UINT32, &value);
}

void sona_put_i32(DBusMessageIter *at, int32_t value) {
    dbus_message_iter_append_basic(at, DBUS_TYPE_INT32, &value);
}

void sona_put_bool(DBusMessageIter *at, bool value) {
    dbus_bool_t b = value;
    dbus_message_iter_append_basic(at, DBUS_TYPE_BOOLEAN, &b);
}

static void open_variant(DBusMessageIter *at, int type, DBusMessageIter *inside) {
    char signature[2] = { (char)type, 0 };
    dbus_message_iter_open_container(at, DBUS_TYPE_VARIANT, signature, inside);
}

void sona_put_variant_string(DBusMessageIter *at, int type, const char *value) {
    DBusMessageIter inside;
    open_variant(at, type, &inside);
    sona_put_string(&inside, type, value);
    dbus_message_iter_close_container(at, &inside);
}

void sona_put_variant_bool(DBusMessageIter *at, bool value) {
    DBusMessageIter inside;
    open_variant(at, DBUS_TYPE_BOOLEAN, &inside);
    sona_put_bool(&inside, value);
    dbus_message_iter_close_container(at, &inside);
}

void sona_put_variant_u32(DBusMessageIter *at, uint32_t value) {
    DBusMessageIter inside;
    open_variant(at, DBUS_TYPE_UINT32, &inside);
    sona_put_u32(&inside, value);
    dbus_message_iter_close_container(at, &inside);
}

void sona_put_entry_string(DBusMessageIter *dict, const char *key, int type, const char *value) {
    DBusMessageIter entry;
    dbus_message_iter_open_container(dict, DBUS_TYPE_DICT_ENTRY, NULL, &entry);
    sona_put_string(&entry, DBUS_TYPE_STRING, key);
    sona_put_variant_string(&entry, type, value);
    dbus_message_iter_close_container(dict, &entry);
}

void sona_put_entry_bool(DBusMessageIter *dict, const char *key, bool value) {
    DBusMessageIter entry;
    dbus_message_iter_open_container(dict, DBUS_TYPE_DICT_ENTRY, NULL, &entry);
    sona_put_string(&entry, DBUS_TYPE_STRING, key);
    sona_put_variant_bool(&entry, value);
    dbus_message_iter_close_container(dict, &entry);
}

const char *sona_get_string(DBusMessageIter *at) {
    int type = dbus_message_iter_get_arg_type(at);
    if (type != DBUS_TYPE_STRING && type != DBUS_TYPE_OBJECT_PATH) return NULL;
    const char *value = NULL;
    dbus_message_iter_get_basic(at, &value);
    return value;
}

bool sona_dict_find(DBusMessageIter *dict, const char *key, DBusMessageIter *value) {
    if (dbus_message_iter_get_arg_type(dict) != DBUS_TYPE_ARRAY) return false;
    DBusMessageIter entries;
    dbus_message_iter_recurse(dict, &entries);
    for (; dbus_message_iter_get_arg_type(&entries) == DBUS_TYPE_DICT_ENTRY; dbus_message_iter_next(&entries)) {
        DBusMessageIter entry;
        dbus_message_iter_recurse(&entries, &entry);
        const char *name = sona_get_string(&entry);
        if (!name || strcmp(name, key) != 0 || !dbus_message_iter_next(&entry) ||
            dbus_message_iter_get_arg_type(&entry) != DBUS_TYPE_VARIANT) continue;
        dbus_message_iter_recurse(&entry, value);
        return true;
    }
    return false;
}
