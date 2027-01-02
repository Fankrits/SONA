// The session bus. libdbus is loaded when the app starts, so building needs none of its headers
// and a system without it only loses the tray menu and the desktop portal. The declarations
// below are libdbus's stable public ABI (dbus/dbus.h).
#ifndef SONA_DBUS_H
#define SONA_DBUS_H

#include <stdbool.h>
#include <stdint.h>

typedef struct DBusConnection DBusConnection;
typedef struct DBusMessage DBusMessage;
typedef uint32_t dbus_bool_t;

typedef struct {
    void *dummy1;
    void *dummy2;
    uint32_t dummy3;
    int dummy4, dummy5, dummy6, dummy7, dummy8, dummy9, dummy10, dummy11, pad1;
    void *pad2;
    void *pad3;
} DBusMessageIter;

typedef struct {
    const char *name;
    const char *message;
    unsigned int dummy1 : 1, dummy2 : 1, dummy3 : 1, dummy4 : 1, dummy5 : 1;
    void *padding1;
} DBusError;

#define DBUS_BUS_SESSION 0
#define DBUS_TYPE_INVALID 0
#define DBUS_TYPE_BYTE 'y'
#define DBUS_TYPE_BOOLEAN 'b'
#define DBUS_TYPE_INT32 'i'
#define DBUS_TYPE_UINT32 'u'
#define DBUS_TYPE_UINT64 't'
#define DBUS_TYPE_STRING 's'
#define DBUS_TYPE_OBJECT_PATH 'o'
#define DBUS_TYPE_ARRAY 'a'
#define DBUS_TYPE_VARIANT 'v'
#define DBUS_TYPE_STRUCT 'r'
#define DBUS_TYPE_DICT_ENTRY 'e'
#define DBUS_MESSAGE_TYPE_METHOD_CALL 1
#define DBUS_MESSAGE_TYPE_METHOD_RETURN 2
#define DBUS_MESSAGE_TYPE_ERROR 3
#define DBUS_MESSAGE_TYPE_SIGNAL 4
#define DBUS_NAME_FLAG_DO_NOT_QUEUE 4

// X(result, name, arguments) for every function used.
#define SONA_DBUS_FUNCTIONS(X)                                                                        \
    X(void, dbus_error_init, (DBusError *))                                                           \
    X(void, dbus_error_free, (DBusError *))                                                           \
    X(DBusConnection *, dbus_bus_get_private, (int, DBusError *))                                     \
    X(void, dbus_connection_set_exit_on_disconnect, (DBusConnection *, dbus_bool_t))                  \
    X(dbus_bool_t, dbus_connection_get_unix_fd, (DBusConnection *, int *))                            \
    X(dbus_bool_t, dbus_connection_get_is_connected, (DBusConnection *))                              \
    X(dbus_bool_t, dbus_connection_read_write, (DBusConnection *, int))                               \
    X(DBusMessage *, dbus_connection_pop_message, (DBusConnection *))                                 \
    X(dbus_bool_t, dbus_connection_send, (DBusConnection *, DBusMessage *, uint32_t *))               \
    X(void, dbus_connection_flush, (DBusConnection *))                                                \
    X(DBusMessage *, dbus_connection_send_with_reply_and_block,                                       \
      (DBusConnection *, DBusMessage *, int, DBusError *))                                            \
    X(void, dbus_connection_close, (DBusConnection *))                                                \
    X(void, dbus_connection_unref, (DBusConnection *))                                                \
    X(const char *, dbus_bus_get_unique_name, (DBusConnection *))                                     \
    X(void, dbus_bus_add_match, (DBusConnection *, const char *, DBusError *))                        \
    X(void, dbus_bus_remove_match, (DBusConnection *, const char *, DBusError *))                     \
    X(DBusMessage *, dbus_message_new_method_call,                                                    \
      (const char *, const char *, const char *, const char *))                                       \
    X(DBusMessage *, dbus_message_new_method_return, (DBusMessage *))                                 \
    X(DBusMessage *, dbus_message_new_error, (DBusMessage *, const char *, const char *))             \
    X(DBusMessage *, dbus_message_new_signal, (const char *, const char *, const char *))             \
    X(void, dbus_message_unref, (DBusMessage *))                                                      \
    X(int, dbus_message_get_type, (DBusMessage *))                                                    \
    X(const char *, dbus_message_get_path, (DBusMessage *))                                           \
    X(const char *, dbus_message_get_interface, (DBusMessage *))                                      \
    X(const char *, dbus_message_get_member, (DBusMessage *))                                         \
    X(uint32_t, dbus_message_get_reply_serial, (DBusMessage *))                                       \
    X(dbus_bool_t, dbus_message_get_no_reply, (DBusMessage *))                                        \
    X(void, dbus_message_iter_init_append, (DBusMessage *, DBusMessageIter *))                        \
    X(dbus_bool_t, dbus_message_iter_append_basic, (DBusMessageIter *, int, const void *))            \
    X(dbus_bool_t, dbus_message_iter_append_fixed_array, (DBusMessageIter *, int, const void *, int)) \
    X(dbus_bool_t, dbus_message_iter_open_container,                                                  \
      (DBusMessageIter *, int, const char *, DBusMessageIter *))                                      \
    X(dbus_bool_t, dbus_message_iter_close_container, (DBusMessageIter *, DBusMessageIter *))         \
    X(dbus_bool_t, dbus_message_iter_init, (DBusMessage *, DBusMessageIter *))                        \
    X(int, dbus_message_iter_get_arg_type, (DBusMessageIter *))                                       \
    X(void, dbus_message_iter_get_basic, (DBusMessageIter *, void *))                                 \
    X(void, dbus_message_iter_recurse, (DBusMessageIter *, DBusMessageIter *))                        \
    X(dbus_bool_t, dbus_message_iter_next, (DBusMessageIter *))

#define SONA_DBUS_POINTER(result, name, args) extern result (*name) args;
SONA_DBUS_FUNCTIONS(SONA_DBUS_POINTER)
#undef SONA_DBUS_POINTER

typedef void (*SonaReply)(DBusMessage *reply, void *ctx);
typedef bool (*SonaHandler)(DBusMessage *message); // true when the message was its own

bool sona_dbus_open(void);     // connects once; false without a session bus
void sona_dbus_dispatch(void); // handles what has arrived, without waiting
void sona_dbus_handle(SonaHandler handler);
void sona_dbus_match(const char *rule);
void sona_dbus_unmatch(const char *rule); // takes back a rule given to sona_dbus_match
const char *sona_dbus_name(void); // our unique name

// Each of these takes over the message.
void sona_dbus_send(DBusMessage *message);
void sona_dbus_call(DBusMessage *message, SonaReply done, void *ctx);
DBusMessage *sona_dbus_call_now(DBusMessage *message, int ms); // the reply, or NULL

// Appending to and reading from messages.
void sona_put_string(DBusMessageIter *at, int type, const char *value); // 's' or 'o'
void sona_put_u32(DBusMessageIter *at, uint32_t value);
void sona_put_i32(DBusMessageIter *at, int32_t value);
void sona_put_bool(DBusMessageIter *at, bool value);
void sona_put_variant_string(DBusMessageIter *at, int type, const char *value);
void sona_put_variant_bool(DBusMessageIter *at, bool value);
void sona_put_variant_u32(DBusMessageIter *at, uint32_t value);
// A `{sv}` entry of an open `a{sv}`; the value is a string (`s`/`o`), a bool or a u32.
void sona_put_entry_string(DBusMessageIter *dict, const char *key, int type, const char *value);
void sona_put_entry_bool(DBusMessageIter *dict, const char *key, bool value);
// The string at `at` ('s' or 'o'), or NULL.
const char *sona_get_string(DBusMessageIter *at);
// Looks `key` up in the `a{sv}` at `dict`, leaving `value` inside its variant.
bool sona_dict_find(DBusMessageIter *dict, const char *key, DBusMessageIter *value);

#endif
