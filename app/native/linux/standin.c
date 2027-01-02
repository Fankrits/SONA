// The island while Blood UI's window is closed (app/rest.blood): a window of our own in the
// closed island's shape, which the X server draws without a GPU. It holds a blank island drawn
// here, or the picture the island's window showed, which the app may paint what moves on. The
// pointer coming onto it is reported as hovering, and the app then brings the island's window
// back to take its place.
//
// X11 only: on a Wayland session the island's window stays managed, which this could not copy.
#include "linux.h"

#include <math.h>
#include <poll.h>
#include <stdlib.h>
#include <xcb/shape.h>

#define RETIRE_TICK_MS 100
#define RETIRE_TICKS 2   // ticks the island's window is up before this one goes: it has drawn
#define RETIRE_LIMIT 30  // ticks after which it goes anyway

static struct {
    xcb_window_t window;      // made once, mapped while it stands in
    xcb_gcontext_t gc;        // for painting into it
    bool up;
    int x, y, width, height;  // in root pixels
    bool hovered;             // the app was told the pointer is on it
    bool parked;              // the pointer was on it as it appeared, which is not coming onto it
    int timer;                // while it retires
    int ticks, shown;
} standin = { .timer = -1 };

// ---- The picture ----

// The closed island's outline in pixels, centred at the top of a `width` by `height` picture.
typedef struct {
    int width, height;
    float ear, top, bottom, border;
} Shape;

static float unit(float v) { return v < 0 ? 0 : v > 1 ? 1 : v; }

// How far a point is outside a box around the origin, negative inside, its corners rounded by
// `top` above the origin and by `bottom` below it.
static float outside(float x, float y, float half_width, float half_height, float top, float bottom) {
    float r = y < 0 ? top : bottom;
    float qx = fabsf(x) - half_width + r, qy = fabsf(y) - half_height + r;
    return fminf(fmaxf(qx, qy), 0) + hypotf(fmaxf(qx, 0), fmaxf(qy, 0)) - r;
}

// The share of the pixel at (column, row) the island covers, and in `border` the share that is
// its border.
static float coverage(const Shape *s, int column, int row, float *border) {
    float x = (float)column + 0.5f, y = (float)row + 0.5f;
    float middle = s->width / 2.0f, half_height = s->height / 2.0f;
    float distance = outside(x - middle, y - half_height, middle - s->ear, half_height, s->top, s->bottom);
    float covered = unit(0.5f - distance);
    *border = s->border > 0 ? covered - unit(0.5f - distance - s->border) : 0;
    // The ears, the concave joins with the screen's edge: a square with a quarter circle cut out.
    float from_side = x < middle ? x : s->width - x;
    if (from_side - 0.5f < s->ear && y < s->ear) {
        float in_square = unit(s->ear - (from_side - 0.5f));
        covered = fminf(1, covered + in_square * unit(hypotf(from_side, y - s->ear) - s->ear + 0.5f));
    }
    return covered;
}

// Premultiplied, with smooth edges, where the window can be see-through; else hard edges.
static void paint(const Shape *s, uint32_t colour, bool smooth, uint32_t *pixels) {
    for (int row = 0; row < s->height; row++) {
        for (int column = 0; column < s->width; column++) {
            float border, covered = coverage(s, column, row, &border);
            if (!smooth) border = border >= 0.5f;
            uint32_t pixel = (smooth ? (uint32_t)lroundf(covered * 255) : 255u) << 24;
            // The body is black, so only the border adds colour.
            for (int shift = 0; shift < 24; shift += 8) {
                pixel |= (uint32_t)lroundf((float)((colour >> shift) & 0xff) * border) << shift;
            }
            pixels[row * s->width + column] = pixel;
        }
    }
}

// Cuts the window to the island's outline, which in each row is one run of pixels.
static void cut(const Shape *s) {
    xcb_rectangle_t *rows = malloc(sizeof *rows * (size_t)s->height);
    if (!rows) return;
    for (int row = 0; row < s->height; row++) {
        int from = 0;
        float border;
        while (from < s->width / 2 && coverage(s, from, row, &border) < 0.5f) from++;
        rows[row] = (xcb_rectangle_t){ (int16_t)from, (int16_t)row, (uint16_t)(s->width - 2 * from), 1 };
    }
    xcb_shape_rectangles(sona_x.conn, XCB_SHAPE_SO_SET, XCB_SHAPE_SK_BOUNDING, XCB_CLIP_ORDERING_UNSORTED,
                         standin.window, 0, 0, (uint32_t)s->height, rows);
    free(rows);
}

// ---- The window ----

static void make_window(xcb_visualid_t visual) {
    xcb_connection_t *c = sona_x.conn;
    standin.window = xcb_generate_id(c);
    uint32_t events = XCB_EVENT_MASK_ENTER_WINDOW | XCB_EVENT_MASK_LEAVE_WINDOW | XCB_EVENT_MASK_POINTER_MOTION |
                      XCB_EVENT_MASK_BUTTON_PRESS | XCB_EVENT_MASK_VISIBILITY_CHANGE; // clicks stop here
    if (visual) {
        xcb_colormap_t colormap = xcb_generate_id(c);
        xcb_create_colormap(c, XCB_COLORMAP_ALLOC_NONE, colormap, sona_x.root, visual);
        uint32_t values[] = { 0, 0, 1, events, colormap };
        xcb_create_window(c, 32, standin.window, sona_x.root, 0, 0, 1, 1, 0, XCB_WINDOW_CLASS_INPUT_OUTPUT, visual,
                          XCB_CW_BACK_PIXEL | XCB_CW_BORDER_PIXEL | XCB_CW_OVERRIDE_REDIRECT | XCB_CW_EVENT_MASK |
                              XCB_CW_COLORMAP, values);
    } else {
        uint32_t values[] = { 1, events };
        xcb_create_window(c, XCB_COPY_FROM_PARENT, standin.window, sona_x.root, 0, 0, 1, 1, 0,
                          XCB_WINDOW_CLASS_INPUT_OUTPUT, XCB_COPY_FROM_PARENT,
                          XCB_CW_OVERRIDE_REDIRECT | XCB_CW_EVENT_MASK, values);
    }
    xcb_atom_t type = sona_atom("_NET_WM_WINDOW_TYPE_NOTIFICATION"); // as the island's window
    xcb_change_property(c, XCB_PROP_MODE_REPLACE, standin.window, sona_atom("_NET_WM_WINDOW_TYPE"), XCB_ATOM_ATOM,
                        32, 1, &type);
    standin.gc = xcb_generate_id(c);
    xcb_create_gc(c, standin.gc, standin.window, 0, NULL);
}

// Gives the window its picture, which the server repaints it from by itself: the island's
// window's with `copy`, else a blank island.
static bool show_picture(const Shape *s, uint32_t colour, bool copy) {
    xcb_connection_t *c = sona_x.conn;
    xcb_visualid_t visual = sona_x.composited ? sona_x_argb_visual() : 0;
    uint32_t *pixels = malloc((size_t)s->width * (size_t)s->height * sizeof *pixels);
    if (!pixels) return false;
    if (!copy) {
        paint(s, colour, visual != 0, pixels);
    } else if (!visual || !sona_window_copy(s->width, s->height, pixels)) {
        free(pixels);
        return false;
    }
    if (!standin.window) make_window(visual);
    uint8_t depth = visual ? 32 : sona_x.screen->root_depth;
    xcb_pixmap_t picture = xcb_generate_id(c);
    xcb_create_pixmap(c, depth, picture, sona_x.root, (uint16_t)s->width, (uint16_t)s->height);
    xcb_gcontext_t gc = xcb_generate_id(c);
    xcb_create_gc(c, gc, picture, 0, NULL);
    xcb_put_image(c, XCB_IMAGE_FORMAT_Z_PIXMAP, picture, gc, (uint16_t)s->width, (uint16_t)s->height, 0, 0, 0, depth,
                  (uint32_t)(s->width * s->height * 4), (const uint8_t *)pixels);
    free(pixels);
    xcb_change_window_attributes(c, standin.window, XCB_CW_BACK_PIXMAP, &picture);
    xcb_free_gc(c, gc);
    xcb_free_pixmap(c, picture); // the window keeps it
    if (!visual) cut(s);
    return true;
}

// Hears of the screen changing size, which moves the island.
static void watch_screen(bool on) {
    uint32_t events = on ? XCB_EVENT_MASK_STRUCTURE_NOTIFY : XCB_EVENT_MASK_NO_EVENT;
    xcb_change_window_attributes(sona_x.conn, sona_x.root, XCB_CW_EVENT_MASK, &events);
}

static bool pointer_on_it(void) {
    xcb_query_pointer_reply_t *at =
        xcb_query_pointer_reply(sona_x.conn, xcb_query_pointer(sona_x.conn, sona_x.root), NULL);
    bool on = at && at->root_x >= standin.x && at->root_x < standin.x + standin.width && at->root_y >= standin.y &&
              at->root_y < standin.y + standin.height;
    free(at);
    return on;
}

static void take_down(void) {
    if (!standin.up) return;
    standin.up = false;
    standin.hovered = false;
    sona_loop_cancel(standin.timer);
    standin.timer = -1;
    sona_figures_forget();
    if (!sona_x.conn) return;
    watch_screen(false);
    xcb_unmap_window(sona_x.conn, standin.window);
    xcb_flush(sona_x.conn);
}

uint32_t sona_standin_supported(void) {
    if (!sona_x.conn || sona_x.wayland || !sona_x.shape || sona_loop_open() < 0) return 0;
    return sona_x.composited && sona_x_argb_visual() ? 2 : 1;
}

uint32_t sona_standin_show(float w, float h, float ear, float top, float bottom, uint32_t border, uint32_t copy) {
    if (!sona_standin_supported()) return 0;
    take_down();
    float k = sona_x.scale;
    if (ear < 1) ear = 0; // too small for the island's view to draw
    Shape s = { (int)lroundf((w + 2 * ear) * k), (int)lroundf(h * k), ear * k, top * k, bottom * k,
                border ? k : 0 };
    int x, y;
    if (s.width <= 0 || s.height <= 0 || !sona_window_top(s.width, &x, &y)) return 0;
    if (!show_picture(&s, border, copy != 0)) return 0;
    xcb_connection_t *c = sona_x.conn;
    uint32_t place[] = { (uint32_t)x, (uint32_t)y, (uint32_t)s.width, (uint32_t)s.height, XCB_STACK_MODE_ABOVE };
    xcb_configure_window(c, standin.window,
                         XCB_CONFIG_WINDOW_X | XCB_CONFIG_WINDOW_Y | XCB_CONFIG_WINDOW_WIDTH |
                             XCB_CONFIG_WINDOW_HEIGHT | XCB_CONFIG_WINDOW_STACK_MODE, place);
    xcb_map_window(c, standin.window);
    watch_screen(true);
    standin.up = true;
    standin.x = x;
    standin.y = y;
    standin.width = s.width;
    standin.height = s.height;
    standin.parked = pointer_on_it();
    // The window under it is about to close: nothing more is done with it.
    sona_window_release();
    sona_dnd_moved(); // a drag under way elsewhere keeps its drop window above this one
    xcb_flush(c);
    return 1;
}

void sona_standin_paint(uint32_t x, uint32_t y, uint32_t w, uint32_t h, const uint8_t *rgba, size_t len) {
    // Only a picture copied from the window has anything that moves, and it is 32 bits deep.
    if (!standin.up || !sona_x.composited || w > (uint32_t)standin.width || h > (uint32_t)standin.height ||
        len != (size_t)w * h * 4) return;
    uint32_t *pixels = malloc(len);
    if (!pixels) return;
    for (size_t i = 0; i < (size_t)w * h; i++) {
        const uint8_t *p = rgba + 4 * i;
        pixels[i] = 0xff000000u | (uint32_t)p[0] << 16 | (uint32_t)p[1] << 8 | p[2];
    }
    xcb_put_image(sona_x.conn, XCB_IMAGE_FORMAT_Z_PIXMAP, standin.window, standin.gc, (uint16_t)w, (uint16_t)h,
                  (int16_t)x, (int16_t)y, 0, 32, (uint32_t)len, (const uint8_t *)pixels);
    free(pixels);
    xcb_flush(sona_x.conn);
}

// ---- While it is up ----

static void hover(bool on) {
    if (on == standin.hovered || (on && standin.parked)) return;
    standin.hovered = on;
    sona_event("hover", on ? "1" : "0");
}

static void retire_tick(void *ctx) {
    (void)ctx;
    standin.shown = sona_window_viewable() ? standin.shown + 1 : 0;
    if (standin.shown < RETIRE_TICKS && ++standin.ticks < RETIRE_LIMIT) return;
    // The window follows the pointer from here. One that left before it could do so is reported.
    if (standin.hovered) {
        if (sona_window_pointer_over()) sona_window_report_pointer();
        else hover(false);
    }
    take_down();
}

void sona_standin_retire(void) {
    if (!standin.up || standin.timer >= 0) return;
    sona_gl_hide(); // the window comes back as it first came
    standin.ticks = standin.shown = 0;
    standin.timer = sona_loop_timer(RETIRE_TICK_MS, retire_tick, NULL);
    if (standin.timer < 0) take_down();
}

bool sona_standin_up(void) { return standin.up; }

bool sona_standin_box(float pad_w, float pad_h, int *x, int *y, int *w, int *h) {
    if (!standin.up) return false;
    int wider = (int)lroundf(pad_w * sona_x.scale), taller = (int)lroundf(pad_h * sona_x.scale);
    *x = standin.x - wider / 2;
    *y = standin.y;
    *w = standin.width + wider;
    *h = standin.height + taller;
    return true;
}

void sona_standin_event(const xcb_generic_event_t *event) {
    if (!standin.up) return;
    switch (event->response_type & 0x7f) {
    case XCB_ENTER_NOTIFY: {
        const xcb_enter_notify_event_t *enter = (const void *)event;
        if (enter->event == standin.window) hover(true);
        break;
    }
    case XCB_MOTION_NOTIFY: {
        const xcb_motion_notify_event_t *motion = (const void *)event;
        if (motion->event == standin.window) hover(true);
        break;
    }
    case XCB_LEAVE_NOTIFY: {
        const xcb_leave_notify_event_t *leave = (const void *)event;
        // One that ends inside it is another window coming over it, not the pointer leaving.
        if (leave->event != standin.window || (leave->event_x >= 0 && leave->event_x < standin.width &&
            leave->event_y >= 0 && leave->event_y < standin.height)) break;
        standin.parked = false;
        hover(false);
        break;
    }
    case XCB_VISIBILITY_NOTIFY: {
        const xcb_visibility_notify_event_t *visibility = (const void *)event;
        // Another window that asks to be on top covered it. The returning island and our own drop
        // window do so as well, and stay above.
        if (visibility->window == standin.window && visibility->state != XCB_VISIBILITY_UNOBSCURED &&
            standin.timer < 0 && !sona_dnd_active()) sona_window_raise(standin.window);
        break;
    }
    case XCB_CONFIGURE_NOTIFY: {
        const xcb_configure_notify_event_t *configure = (const void *)event;
        if (configure->window == sona_x.root) sona_event("screen", NULL);
        break;
    }
    default:
        break;
    }
}

// With no window of Blood UI's, nothing watches the loop's descriptor, so this waits on it.
void sona_standin_wait(uint32_t ms) {
    sona_loop_pump(); // what xcb and libdbus have already read shows on no descriptor
    if (!sona_events_empty()) return;
    struct pollfd fd = { .fd = sona_loop_open(), .events = POLLIN };
    if (fd.fd >= 0) poll(&fd, 1, (int)ms);
}
