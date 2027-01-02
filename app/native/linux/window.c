// Blood UI's island window, changed from our connection: above everything and without a frame,
// clickable only on the island itself (an input shape), and given the keyboard when asked.
//
// On an X11 session the window is override-redirect, so no window manager moves or frames it.
// On a Wayland session (XWayland) it stays managed, as a compositor only gives the keyboard to
// managed windows.
#include "linux.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include <xcb/shape.h>

#define TITLE "SONA"      // the island's; the settings window's differs
#define SEARCH_TURNS 40   // turns of the app's loop to look for the window before giving up
#define RAISE_EVERY_MS 500
#define SCROLL_LEFT 6     // the buttons X reports sideways scrolling as
#define SCROLL_RIGHT 7
#define SCROLL_STEP 32    // points of swipe each one is worth
#define EGL_VENDORS "__EGL_VENDOR_LIBRARY_FILENAMES"

static struct {
    xcb_window_t window;
    bool override_redirect;
    bool returns;              // the window before it was closed to rest
    int searches;
    uint16_t width, height;    // of the window, in pixels
    float w, h;                // the hit box in points; 0 for the whole window
    uint32_t flags;
    xcb_rectangle_t applied;   // the input shape now set
    bool shaped;
    bool keys;                 // the app has the keyboard
    xcb_window_t focus_before;
    xcb_window_t active_before;
} island;

static int64_t raised_ms; // when a window of ours was last put back on top

static int64_t now_ms(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (int64_t)t.tv_sec * 1000 + t.tv_nsec / 1000000;
}

xcb_window_t sona_window_island(void) { return island.window; }

static bool is_ours(xcb_window_t window) {
    size_t len = 0;
    char *title = sona_x_property(window, XCB_ATOM_WM_NAME, XCB_ATOM_STRING, &len);
    bool ours = title && strcmp(title, TITLE) == 0;
    free(title);
    return ours;
}

// A root child with our process id and the island's title; 0 while Blood UI has not made it.
static xcb_window_t find_island(void) {
    xcb_connection_t *c = sona_x.conn;
    xcb_query_tree_reply_t *tree = xcb_query_tree_reply(c, xcb_query_tree(c, sona_x.root), NULL);
    if (!tree) return XCB_WINDOW_NONE;
    int count = xcb_query_tree_children_length(tree);
    const xcb_window_t *children = xcb_query_tree_children(tree);
    xcb_atom_t pid_atom = sona_atom("_NET_WM_PID");
    xcb_get_property_cookie_t *asked = malloc(sizeof *asked * (size_t)(count > 0 ? count : 1));
    xcb_window_t found = XCB_WINDOW_NONE;
    if (asked) {
        for (int i = 0; i < count; i++) {
            asked[i] = xcb_get_property(c, 0, children[i], pid_atom, XCB_ATOM_CARDINAL, 0, 1);
        }
        for (int i = 0; i < count; i++) {
            xcb_get_property_reply_t *pid = xcb_get_property_reply(c, asked[i], NULL);
            if (!found && pid && pid->format == 32 && pid->value_len == 1 &&
                *(const uint32_t *)xcb_get_property_value(pid) == (uint32_t)getpid() && is_ours(children[i])) {
                found = children[i];
            }
            free(pid);
        }
    }
    free(asked);
    free(tree);
    return found;
}

static void apply_shape(void) {
    if (!island.window || !sona_x.shape) return;
    if (island.w <= 0 || island.h <= 0) {
        if (island.shaped) {
            xcb_shape_mask(sona_x.conn, XCB_SHAPE_SO_SET, XCB_SHAPE_SK_INPUT, island.window, 0, 0, XCB_PIXMAP_NONE);
        }
        island.shaped = false;
        return;
    }
    long w = lroundf(island.w * sona_x.scale), h = lroundf(island.h * sona_x.scale);
    if (w > island.width) w = island.width;
    if (h > island.height) h = island.height;
    xcb_rectangle_t rect = { (int16_t)((island.width - w) / 2), 0, (uint16_t)w, (uint16_t)h };
    if (island.shaped && memcmp(&rect, &island.applied, sizeof rect) == 0) return;
    xcb_shape_rectangles(sona_x.conn, XCB_SHAPE_SO_SET, XCB_SHAPE_SK_INPUT, XCB_CLIP_ORDERING_UNSORTED,
                         island.window, 0, 0, 1, &rect);
    island.applied = rect;
    island.shaped = true;
}

static void set_property_atoms(xcb_window_t window, const char *name, const char *value) {
    xcb_atom_t atom = sona_atom(value);
    xcb_change_property(sona_x.conn, XCB_PROP_MODE_REPLACE, window, sona_atom(name), XCB_ATOM_ATOM, 32, 1, &atom);
}

void sona_window_accept_keys(xcb_window_t window, bool accept) {
    uint32_t hints[9] = { 1, accept }; // WM_HINTS with its input field alone
    xcb_change_property(sona_x.conn, XCB_PROP_MODE_REPLACE, window, XCB_ATOM_WM_HINTS, XCB_ATOM_WM_HINTS, 32, 9,
                        hints);
}

static void set_up_window(void) {
    xcb_connection_t *c = sona_x.conn;
    xcb_get_geometry_reply_t *geometry = xcb_get_geometry_reply(c, xcb_get_geometry(c, island.window), NULL);
    if (geometry) {
        island.width = geometry->width;
        island.height = geometry->height;
    }
    free(geometry);
    island.override_redirect = !sona_x.wayland;
    if (island.override_redirect) {
        uint32_t on = 1; // before the first map, so the window manager never sees it
        xcb_change_window_attributes(c, island.window, XCB_CW_OVERRIDE_REDIRECT, &on);
        set_property_atoms(island.window, "_NET_WM_WINDOW_TYPE", "_NET_WM_WINDOW_TYPE_NOTIFICATION");
    } else {
        // Motif's hint for no title bar or border, which compositors honour.
        uint32_t hints[5] = { 2, 0, 0, 0, 0 };
        xcb_atom_t motif = sona_atom("_MOTIF_WM_HINTS");
        xcb_change_property(c, XCB_PROP_MODE_REPLACE, island.window, motif, motif, 32, 5, hints);
        // A compositor may give a managed window the keyboard as it appears, which one that comes
        // back from a rest must not take from what is being typed into. The first window is left
        // as it is: sway carries drags to X windows only once one of them has had the keyboard.
        if (island.returns) sona_window_accept_keys(island.window, false);
    }
    uint32_t events = XCB_EVENT_MASK_STRUCTURE_NOTIFY | XCB_EVENT_MASK_VISIBILITY_CHANGE |
                      XCB_EVENT_MASK_ENTER_WINDOW;
    // In a Wayland session the stand-in has to know the pointer left as this window took over.
    if (!island.override_redirect) events |= XCB_EVENT_MASK_LEAVE_WINDOW;
    xcb_change_window_attributes(c, island.window, XCB_CW_EVENT_MASK, &events);
    // Blood UI's X11 window passes only vertical scrolling on, so sideways scrolling (a
    // two-finger swipe or a tilted wheel) is taken from it here.
    for (uint8_t button = SCROLL_LEFT; button <= SCROLL_RIGHT; button++) {
        xcb_grab_button(c, 0, island.window, XCB_EVENT_MASK_BUTTON_PRESS, XCB_GRAB_MODE_ASYNC, XCB_GRAB_MODE_ASYNC,
                        XCB_WINDOW_NONE, XCB_CURSOR_NONE, button, XCB_MOD_MASK_ANY);
    }
    apply_shape();
    xcb_flush(c);
}

// ---- OpenGL ----
// Blood UI draws with Vulkan alone, but its GPU library starts OpenGL as well, which holds tens of
// megabytes. With no EGL vendor to load, OpenGL does not start. The setting is taken back once the
// window is up, so that what is opened from here finds the system as it was.

static bool gl_hidden;

void sona_gl_hide(void) {
    gl_hidden = !getenv(EGL_VENDORS) && setenv(EGL_VENDORS, "/dev/null", 0) == 0;
}

static uint32_t ready(uint32_t bits) {
    if (gl_hidden) unsetenv(EGL_VENDORS);
    gl_hidden = false;
    return SONA_WINDOW_READY | bits;
}

// ---- The window ----

uint32_t sona_prepare_window(void) {
    if (!sona_x_open()) return ready(0); // Blood UI's own Wayland window: nothing to do
    if (!island.window) {
        island.window = find_island();
        if (!island.window) return ++island.searches >= SEARCH_TURNS ? ready(0) : 0;
        set_up_window();
    }
    // Without a compositor the empty parts of a full-size window would be black, so it follows
    // the island's size instead.
    return ready(sona_x.shape && sona_x.composited ? SONA_WINDOW_CLICK_THROUGH : 0);
}

// Blood UI places the window itself; it stays put on X, unlike on macOS.
void sona_pin_top(float inset) { (void)inset; }

void sona_set_hit_rect(float w, float h, uint32_t flags) {
    island.w = w;
    island.h = h;
    island.flags = flags;
    if (!sona_x.conn || !island.window) return;
    apply_shape();
    sona_dnd_moved();
    xcb_flush(sona_x.conn);
}

uint32_t sona_window_hit_flags(void) { return island.flags; }

bool sona_window_hit_box(float pad_w, float pad_h, int *x, int *y, int *w, int *h) {
    if (!sona_x.conn) return false;
    if (!island.window) return sona_standin_box(pad_w, pad_h, x, y, w, h);
    xcb_translate_coordinates_reply_t *at = xcb_translate_coordinates_reply(
        sona_x.conn, xcb_translate_coordinates(sona_x.conn, island.window, sona_x.root, 0, 0), NULL);
    if (!at) return false;
    long width = island.w > 0 ? lroundf((island.w + pad_w) * sona_x.scale) : island.width;
    long height = island.h > 0 ? lroundf((island.h + pad_h) * sona_x.scale) : island.height;
    if (width > island.width) width = island.width;
    if (height > island.height) height = island.height;
    *x = at->dst_x + (island.width - (int)width) / 2;
    *y = at->dst_y;
    *w = (int)width;
    *h = (int)height;
    free(at);
    return true;
}

bool sona_window_frame(int *x, int *y, int *w, int *h) {
    if (!sona_x.conn || !island.window) return false;
    xcb_translate_coordinates_reply_t *at = xcb_translate_coordinates_reply(
        sona_x.conn, xcb_translate_coordinates(sona_x.conn, island.window, sona_x.root, 0, 0), NULL);
    if (!at) return false;
    *x = at->dst_x;
    *y = at->dst_y;
    *w = island.width;
    *h = island.height;
    free(at);
    return true;
}

// What a Wayland compositor is told of the island's window, and places and stacks it by.
static const char *const TOLD[] = {
    "WM_CLASS", "WM_NAME", "_NET_WM_NAME", "WM_NORMAL_HINTS", "WM_PROTOCOLS",
    "_MOTIF_WM_HINTS", "_NET_WM_WINDOW_TYPE", "_NET_WM_STATE",
};

void sona_window_dress(xcb_window_t window) {
    if (!sona_x.conn || !island.window) return;
    for (size_t i = 0; i < sizeof TOLD / sizeof *TOLD; i++) {
        xcb_atom_t name = sona_atom(TOLD[i]);
        xcb_get_property_reply_t *value = xcb_get_property_reply(
            sona_x.conn, xcb_get_property(sona_x.conn, 0, island.window, name, XCB_GET_PROPERTY_TYPE_ANY, 0, 64), NULL);
        if (value && value->type != XCB_ATOM_NONE) {
            xcb_change_property(sona_x.conn, XCB_PROP_MODE_REPLACE, window, name, value->type, value->format,
                                value->value_len, xcb_get_property_value(value));
        }
        free(value);
    }
}

bool sona_window_copy(int width, int height, uint32_t *pixels) {
    if (!sona_x.conn || !island.window || !sona_x.composited || width > island.width || height > island.height) {
        return false;
    }
    xcb_get_image_reply_t *image = xcb_get_image_reply(
        sona_x.conn,
        xcb_get_image(sona_x.conn, XCB_IMAGE_FORMAT_Z_PIXMAP, island.window,
                      (int16_t)((island.width - width) / 2), 0, (uint16_t)width, (uint16_t)height, ~0u),
        NULL);
    bool copied = image && image->depth == 32 && xcb_get_image_data_length(image) == width * height * 4;
    if (copied) memcpy(pixels, xcb_get_image_data(image), (size_t)width * (size_t)height * 4);
    free(image);
    // A window not drawn into yet has nothing; the island's body is never see-through.
    return copied && pixels[height / 2 * width + width / 2] >> 24 == 0xff;
}

bool sona_window_shown(void) { return island.window || sona_standin_up(); }

void sona_window_report_pointer(void) {
    if (!sona_x.conn || !island.window) return;
    xcb_query_pointer_reply_t *at =
        xcb_query_pointer_reply(sona_x.conn, xcb_query_pointer(sona_x.conn, island.window), NULL);
    if (!at) return;
    xcb_motion_notify_event_t motion = { 0 };
    motion.response_type = XCB_MOTION_NOTIFY;
    motion.root = sona_x.root;
    motion.event = island.window;
    motion.root_x = at->root_x;
    motion.root_y = at->root_y;
    motion.event_x = at->win_x;
    motion.event_y = at->win_y;
    motion.state = at->mask;
    motion.same_screen = 1;
    xcb_send_event(sona_x.conn, 0, island.window, XCB_EVENT_MASK_POINTER_MOTION, (const char *)&motion);
    xcb_flush(sona_x.conn);
    free(at);
}

void sona_window_release(void) {
    sona_set_key_window(0);
    island.returns = true;
    // Nothing more is heard from it: the next window may well get the same id.
    uint32_t none = XCB_EVENT_MASK_NO_EVENT;
    if (island.window) xcb_change_window_attributes(sona_x.conn, island.window, XCB_CW_EVENT_MASK, &none);
    island.keys = false;
    island.window = XCB_WINDOW_NONE;
    island.searches = 0;
    island.shaped = false;
}

// ---- The keyboard ----

static xcb_window_t focused_window(void) {
    xcb_get_input_focus_reply_t *reply =
        xcb_get_input_focus_reply(sona_x.conn, xcb_get_input_focus(sona_x.conn), NULL);
    xcb_window_t window = reply ? reply->focus : XCB_WINDOW_NONE;
    free(reply);
    return window;
}

static xcb_window_t active_window(void) {
    size_t len = 0;
    uint32_t *value = sona_x_property(sona_x.root, sona_atom("_NET_ACTIVE_WINDOW"), XCB_ATOM_WINDOW, &len);
    xcb_window_t window = value && len >= 4 ? value[0] : XCB_WINDOW_NONE;
    free(value);
    return window;
}

// Asks the window manager to activate `window`, as a pager does (EWMH source 2).
static void activate(xcb_window_t window, xcb_timestamp_t time) {
    uint32_t data[5] = { 2, time, 0, 0, 0 };
    sona_x_message(sona_x.root, window, sona_atom("_NET_ACTIVE_WINDOW"), data,
                   XCB_EVENT_MASK_SUBSTRUCTURE_REDIRECT | XCB_EVENT_MASK_SUBSTRUCTURE_NOTIFY);
}

static bool viewable(void) {
    xcb_get_window_attributes_reply_t *reply = xcb_get_window_attributes_reply(
        sona_x.conn, xcb_get_window_attributes(sona_x.conn, island.window), NULL);
    bool shown = reply && reply->map_state == XCB_MAP_STATE_VIEWABLE;
    free(reply);
    return shown;
}

bool sona_window_viewable(void) { return island.window && viewable(); }

static void take_focus(xcb_timestamp_t time) {
    if (island.override_redirect) {
        xcb_set_input_focus(sona_x.conn, XCB_INPUT_FOCUS_PARENT, island.window, time);
    } else {
        sona_window_accept_keys(island.window, true);
        activate(island.window, time);
    }
}

static void give_focus_back(xcb_timestamp_t time) {
    if (island.override_redirect) {
        xcb_window_t back = island.focus_before > XCB_INPUT_FOCUS_POINTER_ROOT ? island.focus_before
                                                                               : XCB_INPUT_FOCUS_POINTER_ROOT;
        xcb_set_input_focus(sona_x.conn, XCB_INPUT_FOCUS_POINTER_ROOT, back, time);
    }
    if (island.active_before && island.active_before != island.window) activate(island.active_before, time);
}

bool sona_window_pointer_over(void) {
    int x, y, w, h;
    if (!sona_window_hit_box(0, 0, &x, &y, &w, &h)) return false;
    xcb_query_pointer_reply_t *at =
        xcb_query_pointer_reply(sona_x.conn, xcb_query_pointer(sona_x.conn, sona_x.root), NULL);
    bool over = at && at->root_x >= x && at->root_x < x + w && at->root_y >= y && at->root_y < y + h;
    free(at);
    return over;
}

void sona_set_key_window(uint32_t on) {
    bool want = on != 0;
    if (want == island.keys || !sona_x.conn || !island.window) return;
    if (want) {
        if (!viewable()) return; // not mapped yet: asked again on the next turn
        island.focus_before = focused_window();
        island.active_before = active_window();
        take_focus(sona_x_now());
    } else if ((island.flags & SONA_HIT_OPEN) && sona_window_pointer_over()) {
        // Blood UI cancels its input when the window loses the keyboard, which reads as the
        // pointer leaving and would close the island (switching tabs from a text field, say).
        // It is asked again every turn, so the keys go back once the pointer has left.
        return;
    } else if (focused_window() == island.window) {
        // The user may have moved on to another window, which keeps the keyboard.
        give_focus_back(sona_x_now());
    }
    island.keys = want;
    xcb_flush(sona_x.conn);
    if (want) sona_clipboard_focused();
}

static bool has_keyboard(void *ctx) {
    (void)ctx;
    return focused_window() == island.window;
}

void sona_window_take_focus(void) {
    if (!sona_x.conn || !island.window) return;
    sona_set_key_window(1);
    for (int i = 0; i < 20 && island.keys && !has_keyboard(NULL); i++) {
        sona_x_wait(has_keyboard, NULL, 10);
    }
}

void sona_window_raise(xcb_window_t window) {
    int64_t now = now_ms();
    if (now - raised_ms < RAISE_EVERY_MS) return;
    raised_ms = now;
    uint32_t above = XCB_STACK_MODE_ABOVE;
    xcb_configure_window(sona_x.conn, window, XCB_CONFIG_WINDOW_STACK_MODE, &above);
}

void sona_window_event(const xcb_generic_event_t *event) {
    if (!island.window) return;
    switch (event->response_type & 0x7f) {
    case XCB_CONFIGURE_NOTIFY: {
        const xcb_configure_notify_event_t *configure = (const void *)event;
        if (configure->window != island.window) break;
        island.width = configure->width;
        island.height = configure->height;
        apply_shape();
        sona_dnd_moved();
        break;
    }
    case XCB_MAP_NOTIFY: {
        const xcb_map_notify_event_t *map = (const void *)event;
        if (map->window != island.window || island.override_redirect) break;
        // Kept out of the task bar and the window switcher.
        uint32_t data[5] = { 1, sona_atom("_NET_WM_STATE_SKIP_TASKBAR"), sona_atom("_NET_WM_STATE_SKIP_PAGER"), 1, 0 };
        sona_x_message(sona_x.root, island.window, sona_atom("_NET_WM_STATE"), data,
                       XCB_EVENT_MASK_SUBSTRUCTURE_REDIRECT | XCB_EVENT_MASK_SUBSTRUCTURE_NOTIFY);
        break;
    }
    case XCB_VISIBILITY_NOTIFY: {
        const xcb_visibility_notify_event_t *visibility = (const void *)event;
        // Another window that asks to be on top covered it. During a drag our own drop window does.
        if (visibility->window == island.window && visibility->state != XCB_VISIBILITY_UNOBSCURED &&
            island.override_redirect && !sona_dnd_active()) sona_window_raise(island.window);
        break;
    }
    case XCB_ENTER_NOTIFY: {
        const xcb_enter_notify_event_t *enter = (const void *)event;
        // Nothing gives an override-redirect window the keyboard back on a click, so it takes it
        // again when the pointer returns while the app wants it.
        if (enter->event == island.window && island.keys && island.override_redirect &&
            focused_window() != island.window) take_focus(enter->time);
        break;
    }
    case XCB_BUTTON_PRESS: {
        const xcb_button_press_event_t *press = (const void *)event;
        if (press->event != island.window || !(island.flags & SONA_HIT_OPEN)) break;
        if (press->detail != SCROLL_LEFT && press->detail != SCROLL_RIGHT) break;
        // Signed as Blood UI signs a wheel on macOS and Windows: scrolling right is positive, and
        // moves to the tab on the right.
        char dx[8];
        snprintf(dx, sizeof dx, "%d", press->detail == SCROLL_RIGHT ? SCROLL_STEP : -SCROLL_STEP);
        sona_event("swipe", dx);
        break;
    }
    case XCB_DESTROY_NOTIFY: {
        const xcb_destroy_notify_event_t *destroy = (const void *)event;
        if (destroy->window == island.window) island.window = XCB_WINDOW_NONE;
        break;
    }
    default:
        break;
    }
}
