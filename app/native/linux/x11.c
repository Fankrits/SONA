// Our connection to the X server, next to Blood UI's own: the island's window can be found and
// changed from it, and the selections, hotkeys and drags arrive on it.
#include "linux.h"

#include <math.h>
#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <xcb/shape.h>
#include <xcb/xfixes.h>

SonaX sona_x;

#define ATOM_CAP 96

typedef struct {
    char *name; // the cache's own copy
    xcb_atom_t atom;
} Atom;

static Atom atoms[ATOM_CAP];
static size_t atom_count;

xcb_atom_t sona_atom(const char *name) {
    for (size_t i = 0; i < atom_count; i++) {
        if (strcmp(atoms[i].name, name) == 0) return atoms[i].atom;
    }
    xcb_intern_atom_reply_t *reply = xcb_intern_atom_reply(
        sona_x.conn, xcb_intern_atom(sona_x.conn, 0, (uint16_t)strlen(name), name), NULL);
    xcb_atom_t atom = reply ? reply->atom : XCB_ATOM_NONE;
    free(reply);
    char *copy = atom != XCB_ATOM_NONE && atom_count < ATOM_CAP ? strdup(name) : NULL;
    if (copy) atoms[atom_count++] = (Atom){ copy, atom };
    return atom;
}

void *sona_x_property(xcb_window_t window, xcb_atom_t property, xcb_atom_t type, size_t *len) {
    *len = 0;
    if (!sona_x.conn || window == XCB_WINDOW_NONE || property == XCB_ATOM_NONE) return NULL;
    xcb_get_property_reply_t *reply = xcb_get_property_reply(
        sona_x.conn, xcb_get_property(sona_x.conn, 0, window, property, type, 0, 1 << 22), NULL);
    void *value = NULL;
    if (reply && reply->type != XCB_ATOM_NONE && reply->bytes_after == 0) {
        size_t bytes = (size_t)xcb_get_property_value_length(reply);
        value = malloc(bytes + 1);
        if (value) {
            memcpy(value, xcb_get_property_value(reply), bytes);
            ((char *)value)[bytes] = '\0';
            *len = bytes;
        }
    }
    free(reply);
    return value;
}

// Blood UI's scale: the last Xft.dpi in the root's RESOURCE_MANAGER over 96, from 1 to 4.
static float read_scale(void) {
    size_t len = 0;
    char *resources = sona_x_property(sona_x.root, XCB_ATOM_RESOURCE_MANAGER, XCB_ATOM_STRING, &len);
    float scale = 1.0f;
    char *save = NULL;
    for (char *line = resources ? strtok_r(resources, "\n", &save) : NULL; line;
         line = strtok_r(NULL, "\n", &save)) {
        while (*line == ' ' || *line == '\t') line++;
        if (strncmp(line, "Xft.dpi", 7) != 0) continue;
        line += 7;
        while (*line == ' ' || *line == '\t') line++;
        if (*line != ':') continue;
        char *end = NULL;
        double dpi = strtod(line + 1, &end);
        float s = end != line + 1 && isfinite(dpi) && dpi > 0 ? (float)(dpi / 96.0) : 1.0f;
        scale = s < 1.0f ? 1.0f : s > 4.0f ? 4.0f : s;
    }
    free(resources);
    return scale;
}

bool sona_x_open(void) {
    if (sona_x.conn) return true;
    const char *display = getenv("DISPLAY");
    if (!display || !*display) return false;
    int number = 0;
    xcb_connection_t *conn = xcb_connect(NULL, &number);
    if (xcb_connection_has_error(conn)) {
        xcb_disconnect(conn);
        return false;
    }
    xcb_screen_iterator_t it = xcb_setup_roots_iterator(xcb_get_setup(conn));
    for (int i = 0; i < number && it.rem; i++) xcb_screen_next(&it);
    if (!it.rem) {
        xcb_disconnect(conn);
        return false;
    }
    sona_x.conn = conn;
    sona_x.screen = it.data;
    sona_x.root = it.data->root;
    sona_x.time = XCB_CURRENT_TIME;

    sona_x.helper = xcb_generate_id(conn);
    uint32_t events = XCB_EVENT_MASK_PROPERTY_CHANGE;
    xcb_create_window(conn, XCB_COPY_FROM_PARENT, sona_x.helper, sona_x.root, -1, -1, 1, 1, 0,
                      XCB_WINDOW_CLASS_INPUT_ONLY, XCB_COPY_FROM_PARENT, XCB_CW_EVENT_MASK, &events);

    const xcb_query_extension_reply_t *fixes = xcb_get_extension_data(conn, &xcb_xfixes_id);
    if (fixes && fixes->present) {
        xcb_xfixes_query_version_reply_t *version = xcb_xfixes_query_version_reply(
            conn, xcb_xfixes_query_version(conn, XCB_XFIXES_MAJOR_VERSION, XCB_XFIXES_MINOR_VERSION), NULL);
        if (version) sona_x.xfixes = fixes->first_event;
        free(version);
    }
    const xcb_query_extension_reply_t *shape = xcb_get_extension_data(conn, &xcb_shape_id);
    if (shape && shape->present) {
        xcb_shape_query_version_reply_t *version =
            xcb_shape_query_version_reply(conn, xcb_shape_query_version(conn), NULL);
        // Input shapes came with version 1.1.
        sona_x.shape = version && (version->major_version > 1 || version->minor_version >= 1);
        free(version);
    }
    sona_x.scale = read_scale();
    const char *session = getenv("XDG_SESSION_TYPE");
    sona_x.wayland = getenv("SONA_WAYLAND_DISPLAY") || (session && strcmp(session, "wayland") == 0);
    // A compositing manager owns the screen's selection; a Wayland compositor always composites.
    char manager[24];
    snprintf(manager, sizeof manager, "_NET_WM_CM_S%d", number);
    xcb_get_selection_owner_reply_t *owner =
        xcb_get_selection_owner_reply(conn, xcb_get_selection_owner(conn, sona_atom(manager)), NULL);
    sona_x.composited = sona_x.wayland || (owner && owner->owner != XCB_WINDOW_NONE);
    free(owner);
    xcb_flush(conn);
    return true;
}

xcb_visualid_t sona_x_argb_visual(void) {
    xcb_depth_iterator_t depth = xcb_screen_allowed_depths_iterator(sona_x.screen);
    for (; depth.rem; xcb_depth_next(&depth)) {
        if (depth.data->depth != 32) continue;
        xcb_visualtype_iterator_t visual = xcb_depth_visuals_iterator(depth.data);
        for (; visual.rem; xcb_visualtype_next(&visual)) {
            if (visual.data->_class == XCB_VISUAL_CLASS_TRUE_COLOR) return visual.data->visual_id;
        }
    }
    return 0;
}

static void note_time(const xcb_generic_event_t *event) {
    xcb_timestamp_t time = XCB_CURRENT_TIME;
    switch (event->response_type & 0x7f) {
    case XCB_KEY_PRESS:
    case XCB_KEY_RELEASE:
        time = ((const xcb_key_press_event_t *)event)->time;
        break;
    case XCB_BUTTON_PRESS:
    case XCB_BUTTON_RELEASE:
        time = ((const xcb_button_press_event_t *)event)->time;
        break;
    case XCB_PROPERTY_NOTIFY:
        time = ((const xcb_property_notify_event_t *)event)->time;
        break;
    default:
        break;
    }
    if (time != XCB_CURRENT_TIME) sona_x.time = time;
}

// The one sona_x_now is waiting on, answered by a change to our own property.
typedef struct {
    xcb_timestamp_t time;
} Stamp;

static Stamp *stamping;

static void note_stamp(const xcb_generic_event_t *event) {
    const xcb_property_notify_event_t *property = (const void *)event;
    if (stamping && (event->response_type & 0x7f) == XCB_PROPERTY_NOTIFY &&
        property->window == sona_x.helper && property->atom == sona_atom("SONA_TIME")) {
        stamping->time = property->time;
    }
}

static void handle(xcb_generic_event_t *event) {
    if (event->response_type == 0) return; // an error for an unchecked request
    note_time(event);
    note_stamp(event);
    sona_window_event(event);
    sona_standin_event(event);
    sona_hotkeys_event(event);
    sona_clipboard_event(event);
    sona_dnd_event(event);
}

void sona_x_dispatch(void) {
    if (!sona_x.conn) return;
    xcb_generic_event_t *event;
    while ((event = xcb_poll_for_event(sona_x.conn))) {
        handle(event);
        free(event);
    }
    if (xcb_connection_has_error(sona_x.conn)) {
        sona_loop_unwatch(xcb_get_file_descriptor(sona_x.conn));
        sona_x.conn = NULL; // the server has gone, and Blood UI with it
        // With only the stand-in up, nothing of Blood UI's is left to notice.
        if (sona_standin_up()) sona_event("menu", "quit");
        return;
    }
    xcb_flush(sona_x.conn);
}

static int64_t now_ms(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (int64_t)t.tv_sec * 1000 + t.tv_nsec / 1000000;
}

bool sona_x_wait(bool (*done)(void *), void *ctx, int ms) {
    int64_t until = now_ms() + ms;
    while (sona_x.conn && !done(ctx)) {
        xcb_flush(sona_x.conn);
        xcb_generic_event_t *event = xcb_poll_for_event(sona_x.conn);
        if (event) {
            handle(event);
            free(event);
            continue;
        }
        if (xcb_connection_has_error(sona_x.conn)) return false;
        int64_t left = until - now_ms();
        if (left <= 0) return false;
        struct pollfd fd = { .fd = xcb_get_file_descriptor(sona_x.conn), .events = POLLIN };
        poll(&fd, 1, (int)left);
    }
    return sona_x.conn != NULL;
}

static bool stamped(void *ctx) { return ((Stamp *)ctx)->time != XCB_CURRENT_TIME; }

xcb_timestamp_t sona_x_now(void) {
    Stamp stamp = { XCB_CURRENT_TIME };
    Stamp *before = stamping;
    stamping = &stamp;
    // ICCCM 2.1: appending nothing to a property of our own brings back the server's time.
    xcb_change_property(sona_x.conn, XCB_PROP_MODE_APPEND, sona_x.helper, sona_atom("SONA_TIME"),
                        XCB_ATOM_STRING, 8, 0, NULL);
    sona_x_wait(stamped, &stamp, 500);
    stamping = before;
    return stamp.time != XCB_CURRENT_TIME ? stamp.time : sona_x.time;
}

void sona_x_message(xcb_window_t to, xcb_window_t about, xcb_atom_t type, const uint32_t data[5], uint32_t mask) {
    xcb_client_message_event_t message = { 0 };
    message.response_type = XCB_CLIENT_MESSAGE;
    message.format = 32;
    message.window = about;
    message.type = type;
    memcpy(message.data.data32, data, sizeof message.data.data32);
    xcb_send_event(sona_x.conn, 0, to, mask, (const char *)&message);
}
