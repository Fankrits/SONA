// Whether a media player is on the session bus, so that the media helper (media/linux.blood), which
// has to ask `playerctl` again and again, runs only then.
#include "linux.h"

#include <string.h>

#include "../sona.h"
#include "dbus.h"

#define BUS "org.freedesktop.DBus"
#define MPRIS "org.mpris.MediaPlayer2."
#define PROXY MPRIS "playerctld" // stays on the bus with no player of its own
#define CHANGES                                                                          \
    "type='signal',sender='" BUS "',interface='" BUS "',member='NameOwnerChanged'," \
    "arg0namespace='org.mpris.MediaPlayer2'"

static struct {
    bool watching;
    bool stale; // a player came or went since the bus was last asked
    bool present;
} players;

static bool is_player(const char *name) {
    return name && strncmp(name, MPRIS, strlen(MPRIS)) == 0 && strcmp(name, PROXY) != 0;
}

static bool handle(DBusMessage *message) {
    const char *member = dbus_message_get_member(message);
    if (dbus_message_get_type(message) != DBUS_MESSAGE_TYPE_SIGNAL || !member ||
        strcmp(member, "NameOwnerChanged") != 0) return false;
    DBusMessageIter at;
    if (dbus_message_iter_init(message, &at) && is_player(sona_get_string(&at))) players.stale = true;
    return false; // the tray listens to this signal too
}

// Asks the bus for its names. True also when it can't be asked, which starts the helper as before.
static bool find(void) {
    DBusMessage *reply = sona_dbus_call_now(
        dbus_message_new_method_call(BUS, "/org/freedesktop/DBus", BUS, "ListNames"), 1000);
    if (!reply) return true;
    bool found = false, listed = false;
    DBusMessageIter at, names;
    if (dbus_message_iter_init(reply, &at) && dbus_message_iter_get_arg_type(&at) == DBUS_TYPE_ARRAY) {
        listed = true;
        dbus_message_iter_recurse(&at, &names);
        do {
            found = found || is_player(sona_get_string(&names));
        } while (!found && dbus_message_iter_next(&names));
    }
    dbus_message_unref(reply);
    return found || !listed;
}

uint32_t sona_media_players(uint32_t on) {
    if (!on) {
        if (players.watching) sona_dbus_unmatch(CHANGES);
        players.watching = false;
        return 0;
    }
    if (!players.watching) {
        if (!sona_dbus_open()) return 1; // nothing to watch: as if a player were there
        sona_dbus_handle(handle);
        sona_dbus_match(CHANGES);
        players.watching = players.stale = true;
    }
    if (players.stale) {
        players.stale = false;
        players.present = find();
    }
    return players.present;
}
