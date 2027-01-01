// File drag and drop by XDND, the protocol every X toolkit and XWayland speak.
//
// Dropping: Blood UI's window cannot take part (XDND messages go to the program that made a
// window), so while another program drags, a clear drop window of ours lies over the island.
// Dragging out: the pointer is held by Blood UI's window, so its place is polled until the button
// is released, and the file is offered to whatever is under it.
#include "linux.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <xcb/shape.h>
#include <xcb/xfixes.h>

#include "selection.h"

#define XDND_VERSION 5
#define PAD_W 40.0f // as macOS widens the closed island's hit box during a file drag
#define PAD_H 16.0f
#define CATCH_POLL_MS 100
#define CATCH_LIMIT_MS 60000
#define DRAG_POLL_MS 16
#define FINISH_WAIT_MS 5000
#define STATUS_WAIT_MS 500

static struct {
    bool taking;             // a drop zone is switched on
    xcb_window_t window;     // the drop window, 0 until the first drag
    bool up;
    uint16_t width, height;  // its size, as last given as its input shape
    int timer;
    int released;            // polls in a row with no button held
    int64_t since;
    // The drag over it.
    xcb_window_t source;     // 0 when none
    bool files;              // it offers files
    bool over;
    int dx;
    bool dropped;            // waiting for the list after a drop
    int64_t dropped_at;
    SonaAnswer list;         // its text/uri-list
} in = { .timer = -1 };

static struct {
    xcb_window_t window;     // owns XdndSelection while we drag
    bool active;
    char *path, *uri;
    xcb_window_t target, proxy;
    uint32_t version;
    bool accepted, waiting, dropped;
    int16_t x, y;            // last sent
    int64_t sent_at, deadline;
    int timer;
} out = { .timer = -1 };

static int64_t now_ms(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (int64_t)t.tv_sec * 1000 + t.tv_nsec / 1000000;
}

static void message(xcb_window_t to, xcb_window_t about, const char *type, uint32_t l0, uint32_t l1, uint32_t l2,
                    uint32_t l3, uint32_t l4) {
    uint32_t data[5] = { l0, l1, l2, l3, l4 };
    sona_x_message(to, about, sona_atom(type), data, XCB_EVENT_MASK_NO_EVENT);
}

bool sona_dnd_active(void) { return in.up; }

// ---- Dropping onto the island ----

// A transparent window needs a compositor; without one it has to be input only, which draws nothing.
static bool composited(void) {
    xcb_get_selection_owner_reply_t *owner = xcb_get_selection_owner_reply(
        sona_x.conn, xcb_get_selection_owner(sona_x.conn, sona_atom("_NET_WM_CM_S0")), NULL);
    bool yes = owner && owner->owner != XCB_WINDOW_NONE;
    free(owner);
    return yes;
}

static xcb_visualid_t argb_visual(void) {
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

static xcb_window_t make_drop_window(void) {
    xcb_connection_t *c = sona_x.conn;
    xcb_window_t window = xcb_generate_id(c);
    uint32_t events = XCB_EVENT_MASK_PROPERTY_CHANGE;
    xcb_visualid_t visual = composited() ? argb_visual() : 0;
    if (visual) {
        xcb_colormap_t colormap = xcb_generate_id(c);
        xcb_create_colormap(c, XCB_COLORMAP_ALLOC_NONE, colormap, sona_x.root, visual);
        uint32_t values[] = { 0, 0, 1, events, colormap };
        xcb_create_window(c, 32, window, sona_x.root, 0, 0, 1, 1, 0, XCB_WINDOW_CLASS_INPUT_OUTPUT, visual,
                          XCB_CW_BACK_PIXEL | XCB_CW_BORDER_PIXEL | XCB_CW_OVERRIDE_REDIRECT | XCB_CW_EVENT_MASK |
                              XCB_CW_COLORMAP, values);
    } else {
        uint32_t values[] = { 1, events };
        xcb_create_window(c, XCB_COPY_FROM_PARENT, window, sona_x.root, 0, 0, 1, 1, 0, XCB_WINDOW_CLASS_INPUT_ONLY,
                          XCB_COPY_FROM_PARENT, XCB_CW_OVERRIDE_REDIRECT | XCB_CW_EVENT_MASK, values);
    }
    uint32_t version = XDND_VERSION;
    xcb_change_property(c, XCB_PROP_MODE_REPLACE, window, sona_atom("XdndAware"), XCB_ATOM_ATOM, 32, 1, &version);
    xcb_atom_t type = sona_atom("_NET_WM_WINDOW_TYPE_DND");
    xcb_change_property(c, XCB_PROP_MODE_REPLACE, window, sona_atom("_NET_WM_WINDOW_TYPE"), XCB_ATOM_ATOM, 32, 1, &type);
    return window;
}

static void place_drop_window(void) {
    bool open = (sona_window_hit_flags() & SONA_HIT_OPEN) != 0;
    int x, y, w, h;
    if (!sona_window_hit_box(open ? 0 : PAD_W, open ? 0 : PAD_H, &x, &y, &w, &h)) return;
    uint32_t values[] = { (uint32_t)x, (uint32_t)y, (uint32_t)(w > 0 ? w : 1), (uint32_t)(h > 0 ? h : 1),
                          XCB_STACK_MODE_ABOVE };
    xcb_configure_window(sona_x.conn, in.window,
                         XCB_CONFIG_WINDOW_X | XCB_CONFIG_WINDOW_Y | XCB_CONFIG_WINDOW_WIDTH |
                             XCB_CONFIG_WINDOW_HEIGHT | XCB_CONFIG_WINDOW_STACK_MODE, values);
    // GTK keeps a window's input shape until the server reports a new one, which a resize does
    // not: without this a drag goes on seeing the closed island's size and leaves the open one.
    xcb_rectangle_t all = { 0, 0, (uint16_t)values[2], (uint16_t)values[3] };
    if (sona_x.shape && (all.width != in.width || all.height != in.height)) {
        in.width = all.width;
        in.height = all.height;
        xcb_shape_rectangles(sona_x.conn, XCB_SHAPE_SO_SET, XCB_SHAPE_SK_INPUT, XCB_CLIP_ORDERING_UNSORTED,
                             in.window, 0, 0, 1, &all);
    }
}

static void leave(void) {
    if (in.over) sona_event("leave", NULL);
    in.over = false;
    in.source = XCB_WINDOW_NONE;
    in.dropped = false;
    sona_selection_clear(&in.list);
}

static void hide(void) {
    if (!in.up) return;
    leave();
    xcb_unmap_window(sona_x.conn, in.window);
    sona_loop_cancel(in.timer);
    in.timer = -1;
    in.up = false;
    xcb_flush(sona_x.conn);
}

// Takes the drop window down when the drag is over without saying so.
static void watch_drag(void *ctx) {
    (void)ctx;
    if (in.dropped) { // waiting for the files, though not for ever
        if (now_ms() - in.dropped_at > FINISH_WAIT_MS) hide();
        return;
    }
    bool held = true;
    // A Wayland drag goes past XWayland, so its buttons cannot be seen there.
    if (!sona_x.wayland) {
        xcb_query_pointer_reply_t *pointer =
            xcb_query_pointer_reply(sona_x.conn, xcb_query_pointer(sona_x.conn, sona_x.root), NULL);
        held = !pointer || (pointer->mask & XCB_BUTTON_MASK_1);
        free(pointer);
    }
    in.released = held ? 0 : in.released + 1;
    if (in.released >= 3 || now_ms() - in.since > CATCH_LIMIT_MS) hide();
}

static void show(void) {
    if (in.up || !in.taking || out.active || !sona_window_island()) return;
    if (!in.window) in.window = make_drop_window();
    place_drop_window();
    xcb_map_window(sona_x.conn, in.window);
    in.up = true;
    in.released = 0;
    in.since = now_ms();
    in.timer = sona_loop_timer(CATCH_POLL_MS, watch_drag, NULL);
    xcb_flush(sona_x.conn);
}

void sona_dnd_moved(void) {
    if (in.up) place_drop_window();
}

// Other programs' drags wake the app only while something takes drops.
static void watch_drags(bool on) {
    if (!sona_x.conn || !sona_x.xfixes || !out.window) return;
    uint32_t events = XCB_XFIXES_SELECTION_EVENT_MASK_SET_SELECTION_OWNER |
                      XCB_XFIXES_SELECTION_EVENT_MASK_SELECTION_WINDOW_DESTROY |
                      XCB_XFIXES_SELECTION_EVENT_MASK_SELECTION_CLIENT_CLOSE;
    xcb_xfixes_select_selection_input(sona_x.conn, out.window, sona_atom("XdndSelection"), on ? events : 0);
    xcb_flush(sona_x.conn);
}

void sona_accept_drops(uint32_t on) {
    if ((on != 0) != in.taking) {
        in.taking = on != 0;
        watch_drags(in.taking);
    }
    if (!in.taking && sona_x.conn) hide();
}

static bool offers_files(const xcb_client_message_event_t *enter) {
    xcb_atom_t uris = sona_atom("text/uri-list");
    const uint32_t *l = enter->data.data32;
    if (!(l[1] & 1)) return l[2] == uris || l[3] == uris || l[4] == uris;
    size_t len = 0;
    xcb_atom_t *types = sona_x_property(l[0], sona_atom("XdndTypeList"), XCB_ATOM_ATOM, &len);
    bool found = false;
    for (size_t i = 0; types && i < len / sizeof *types; i++) found = found || types[i] == uris;
    free(types);
    return found;
}

// The files the list names; to free with free_paths.
static size_t paths_of(const uint8_t *list, char **paths, size_t cap) {
    size_t count = 0;
    const char *line = list ? (const char *)list : "";
    while (*line && count < cap) {
        size_t len = strcspn(line, "\r\n");
        char *path = len && *line != '#' ? sona_uri_path(line, len) : NULL;
        if (path) paths[count++] = path;
        line += len;
        while (*line == '\r' || *line == '\n') line++;
    }
    return count;
}

static void send_status(bool accept) {
    message(in.source, in.source, "XdndStatus", in.window, accept ? 3 : 0, 0, 0,
            accept ? sona_atom("XdndActionCopy") : XCB_ATOM_NONE);
}

static void finish(bool accept) {
    message(in.source, in.source, "XdndFinished", in.window, accept ? 1 : 0,
            accept ? sona_atom("XdndActionCopy") : XCB_ATOM_NONE, 0, 0);
}

// Points right of the island's centre, as desktop_mac.m reports them.
static int offset_of(int root_x) {
    int x, y, w, h;
    if (!sona_window_hit_box(0, 0, &x, &y, &w, &h)) return 0;
    return (int)lroundf((float)(root_x - (x + w / 2)) / sona_x.scale);
}

static void deliver_drop(void) {
    char *paths[SONA_MAX_PATHS];
    size_t count = in.list.failed ? 0 : paths_of(in.list.data, paths, SONA_MAX_PATHS);
    if (count) {
        char dx[16];
        snprintf(dx, sizeof dx, "%d", in.dx);
        sona_event_paths("drop", dx, paths, count);
        in.over = false; // the drop ends it
    }
    finish(count > 0);
    for (size_t i = 0; i < count; i++) free(paths[i]);
    hide();
}

static bool list_has_no_files(void) {
    if (!in.list.done && !in.list.failed) return false; // not known yet
    char *path[1];
    size_t count = in.list.failed ? 0 : paths_of(in.list.data, path, 1);
    if (count) free(path[0]);
    return count == 0;
}

static void position(const xcb_client_message_event_t *event) {
    const uint32_t *l = event->data.data32;
    if (l[0] != in.source) return;
    xcb_timestamp_t time = l[3];
    // Only real files are taken, as on macOS: ask for the list once to know.
    if (in.files && !in.list.asked) {
        sona_selection_ask(&in.list, in.window, sona_atom("XdndSelection"), sona_atom("text/uri-list"), time);
    }
    bool accept = in.files && !list_has_no_files();
    send_status(accept);
    if (!accept) return;
    int dx = offset_of((int16_t)(l[2] >> 16));
    if (!in.over || dx != in.dx) {
        in.over = true;
        in.dx = dx;
        char text[16];
        snprintf(text, sizeof text, "%d", dx);
        sona_event("over", text);
    }
}

static void drop(const xcb_client_message_event_t *event) {
    const uint32_t *l = event->data.data32;
    if (l[0] != in.source) return;
    if (!in.files || list_has_no_files()) {
        finish(false);
        hide();
        return;
    }
    in.dropped = true;
    in.dropped_at = now_ms();
    if (in.list.done) {
        deliver_drop();
    } else if (!in.list.asked) {
        sona_selection_ask(&in.list, in.window, sona_atom("XdndSelection"), sona_atom("text/uri-list"), l[2]);
    }
}

static void drop_event(const xcb_generic_event_t *event) {
    if (!in.up) return;
    if (sona_selection_event(&in.list, in.window, event)) {
        if (in.dropped) {
            deliver_drop();
        } else if (list_has_no_files() && in.over) {
            in.over = false;
            sona_event("leave", NULL);
        }
        return;
    }
    if ((event->response_type & 0x7f) != XCB_CLIENT_MESSAGE) return;
    const xcb_client_message_event_t *cm = (const void *)event;
    if (cm->window != in.window) return;
    if (cm->type == sona_atom("XdndEnter")) {
        leave();
        in.source = cm->data.data32[0];
        in.files = offers_files(cm);
    } else if (cm->type == sona_atom("XdndPosition")) {
        position(cm);
    } else if (cm->type == sona_atom("XdndLeave")) {
        if (cm->data.data32[0] == in.source) leave();
    } else if (cm->type == sona_atom("XdndDrop")) {
        drop(cm);
    }
    xcb_flush(sona_x.conn);
}

// ---- Dragging a file out ----

static uint32_t aware_version(xcb_window_t window) {
    size_t len = 0;
    uint32_t *value = sona_x_property(window, sona_atom("XdndAware"), XCB_ATOM_ATOM, &len);
    uint32_t version = value && len >= 4 ? value[0] : 0;
    free(value);
    return version;
}

// A window that takes messages for another (XdndProxy), which must point to itself.
static xcb_window_t proxy_of(xcb_window_t window) {
    size_t len = 0;
    uint32_t *value = sona_x_property(window, sona_atom("XdndProxy"), XCB_ATOM_WINDOW, &len);
    xcb_window_t proxy = value && len >= 4 ? value[0] : XCB_WINDOW_NONE;
    free(value);
    if (!proxy) return XCB_WINDOW_NONE;
    value = sona_x_property(proxy, sona_atom("XdndProxy"), XCB_ATOM_WINDOW, &len);
    bool valid = value && len >= 4 && value[0] == proxy;
    free(value);
    return valid ? proxy : XCB_WINDOW_NONE;
}

// The window under the point that takes drops: the first XdndAware one from the top down.
static xcb_window_t target_at(int16_t x, int16_t y, xcb_window_t *proxy, uint32_t *version) {
    xcb_window_t window = sona_x.root;
    for (int depth = 0; depth < 32; depth++) {
        xcb_translate_coordinates_reply_t *at = xcb_translate_coordinates_reply(
            sona_x.conn, xcb_translate_coordinates(sona_x.conn, sona_x.root, window, x, y), NULL);
        xcb_window_t child = at ? at->child : XCB_WINDOW_NONE;
        free(at);
        if (!child) return XCB_WINDOW_NONE;
        window = child;
        if (window == sona_window_island()) return XCB_WINDOW_NONE;
        xcb_window_t through = proxy_of(window);
        *version = aware_version(through ? through : window);
        if (*version) {
            *proxy = through ? through : window;
            return window;
        }
    }
    return XCB_WINDOW_NONE;
}

static void send_leave(void) {
    if (out.target) message(out.proxy, out.target, "XdndLeave", out.window, 0, 0, 0, 0);
    out.target = XCB_WINDOW_NONE;
}

static void end_drag(bool done) {
    if (!out.active) return;
    out.active = false;
    sona_loop_cancel(out.timer);
    out.timer = -1;
    xcb_set_selection_owner(sona_x.conn, XCB_WINDOW_NONE, sona_atom("XdndSelection"), XCB_CURRENT_TIME);
    xcb_flush(sona_x.conn);
    sona_event("dragend", done ? "1" : "0");
}

static void drag_tick(void *ctx) {
    (void)ctx;
    if (!out.active) return;
    if (out.dropped) {
        if (now_ms() > out.deadline) end_drag(false);
        return;
    }
    xcb_query_pointer_reply_t *pointer =
        xcb_query_pointer_reply(sona_x.conn, xcb_query_pointer(sona_x.conn, sona_x.root), NULL);
    if (!pointer) return;
    int16_t x = pointer->root_x, y = pointer->root_y;
    bool held = pointer->mask & XCB_BUTTON_MASK_1;
    free(pointer);
    if (!held) {
        if (out.target && out.accepted) {
            out.dropped = true;
            out.deadline = now_ms() + FINISH_WAIT_MS;
            message(out.proxy, out.target, "XdndDrop", out.window, 0, sona_x.time, 0, 0);
            xcb_flush(sona_x.conn);
        } else {
            send_leave();
            end_drag(false);
        }
        return;
    }
    xcb_window_t proxy = XCB_WINDOW_NONE;
    uint32_t version = 0;
    xcb_window_t target = target_at(x, y, &proxy, &version);
    if (target != out.target) {
        send_leave();
        out.target = target;
        out.proxy = proxy;
        out.version = version < XDND_VERSION ? version : XDND_VERSION;
        out.accepted = out.waiting = false;
        out.x = out.y = -1;
        if (target) {
            message(proxy, target, "XdndEnter", out.window, out.version << 24, sona_atom("text/uri-list"),
                    sona_atom("text/plain"), XCB_ATOM_NONE);
        }
    }
    // One position at a time, as XDND asks, but not for ever if the target never answers.
    bool waiting = out.waiting && now_ms() - out.sent_at < STATUS_WAIT_MS;
    if (out.target && !waiting && (x != out.x || y != out.y)) {
        out.x = x;
        out.y = y;
        out.waiting = true;
        out.sent_at = now_ms();
        message(out.proxy, out.target, "XdndPosition", out.window, 0, (uint32_t)(uint16_t)x << 16 | (uint16_t)y,
                sona_x.time, sona_atom("XdndActionCopy"));
    }
    xcb_flush(sona_x.conn);
}

void sona_drag_file(const uint8_t *path, size_t len) {
    char *file = sona_text(path, len);
    bool held = false;
    if (sona_x.conn && out.window && !out.active && file && *file) {
        xcb_query_pointer_reply_t *pointer =
            xcb_query_pointer_reply(sona_x.conn, xcb_query_pointer(sona_x.conn, sona_x.root), NULL);
        // With the button already up, the drag would end at once, wherever the pointer is.
        held = pointer && (pointer->mask & XCB_BUTTON_MASK_1);
        free(pointer);
    }
    if (!held) {
        free(file);
        sona_event("dragend", "0");
        return;
    }
    hide();
    free(out.path);
    free(out.uri);
    out.path = file;
    out.uri = sona_path_uri(file);
    xcb_set_selection_owner(sona_x.conn, out.window, sona_atom("XdndSelection"), sona_x_now());
    out.active = true;
    out.dropped = out.accepted = out.waiting = false;
    out.target = XCB_WINDOW_NONE;
    out.timer = sona_loop_timer(DRAG_POLL_MS, drag_tick, NULL);
    xcb_flush(sona_x.conn);
}

// Answers the target's requests for the dragged file.
static void offer(const xcb_selection_request_event_t *request) {
    xcb_atom_t property = request->property ? request->property : request->target;
    xcb_atom_t text_utf8 = sona_atom("text/plain;charset=utf-8");
    bool sent = out.uri != NULL;
    if (sent && request->target == sona_atom("TARGETS")) {
        xcb_atom_t offered[] = { sona_atom("TARGETS"), sona_atom("text/uri-list"), sona_atom("text/plain"),
                                 text_utf8, sona_atom("UTF8_STRING") };
        xcb_change_property(sona_x.conn, XCB_PROP_MODE_REPLACE, request->requestor, property, XCB_ATOM_ATOM, 32,
                            sizeof offered / sizeof *offered, offered);
    } else if (sent && request->target == sona_atom("text/uri-list")) {
        char *line = NULL;
        if (asprintf(&line, "%s\r\n", out.uri) >= 0) {
            xcb_change_property(sona_x.conn, XCB_PROP_MODE_REPLACE, request->requestor, property, request->target, 8,
                                (uint32_t)strlen(line), line);
            free(line);
        } else {
            sent = false;
        }
    } else if (sent && (request->target == sona_atom("text/plain") || request->target == text_utf8 ||
                        request->target == sona_atom("UTF8_STRING"))) {
        xcb_change_property(sona_x.conn, XCB_PROP_MODE_REPLACE, request->requestor, property, request->target, 8,
                            (uint32_t)strlen(out.path), out.path);
    } else {
        sent = false;
    }
    xcb_selection_notify_event_t notify = { 0 };
    notify.response_type = XCB_SELECTION_NOTIFY;
    notify.time = request->time;
    notify.requestor = request->requestor;
    notify.selection = request->selection;
    notify.target = request->target;
    notify.property = sent ? property : XCB_ATOM_NONE;
    xcb_send_event(sona_x.conn, 0, request->requestor, XCB_EVENT_MASK_NO_EVENT, (const char *)&notify);
    xcb_flush(sona_x.conn);
}

// ---- Events ----

void sona_dnd_init(void) {
    if (!sona_x.conn || out.window) return;
    out.window = xcb_generate_id(sona_x.conn);
    uint32_t events = XCB_EVENT_MASK_PROPERTY_CHANGE;
    xcb_create_window(sona_x.conn, XCB_COPY_FROM_PARENT, out.window, sona_x.root, -1, -1, 1, 1, 0,
                      XCB_WINDOW_CLASS_INPUT_ONLY, XCB_COPY_FROM_PARENT, XCB_CW_EVENT_MASK, &events);
}

void sona_dnd_event(const xcb_generic_event_t *event) {
    if (!out.window) return;
    uint8_t type = event->response_type & 0x7f;
    if (sona_x.xfixes && type == sona_x.xfixes + XCB_XFIXES_SELECTION_NOTIFY) {
        const xcb_xfixes_selection_notify_event_t *change = (const void *)event;
        if (change->selection != sona_atom("XdndSelection")) return;
        if (change->owner == XCB_WINDOW_NONE) {
            if (!in.dropped) hide();
        } else if (change->owner != out.window) {
            show();
        }
        return;
    }
    if (type == XCB_SELECTION_REQUEST) {
        const xcb_selection_request_event_t *request = (const void *)event;
        if (request->owner == out.window) offer(request);
        return;
    }
    if (out.active && type == XCB_CLIENT_MESSAGE) {
        const xcb_client_message_event_t *cm = (const void *)event;
        if (cm->window == out.window && cm->data.data32[0] == out.target) {
            if (cm->type == sona_atom("XdndStatus")) {
                out.accepted = cm->data.data32[1] & 1;
                out.waiting = false;
                return;
            }
            if (cm->type == sona_atom("XdndFinished") && out.dropped) {
                end_drag(out.version < 5 || (cm->data.data32[1] & 1));
                return;
            }
        }
    }
    drop_event(event);
}
