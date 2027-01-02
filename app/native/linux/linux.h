// What the Linux modules share. Everything runs on the app's main thread: Blood UI watches the
// one descriptor sona_start returns, and each call handles what has arrived since the last.
#ifndef SONA_LINUX_H
#define SONA_LINUX_H

#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <sys/types.h>
#include <xcb/xcb.h>

#include "../common/events.h"
#include "../common/text.h"
#include "../sona.h"

// loop.c: an epoll set of everything this side waits on.
typedef void (*SonaReady)(void *ctx);
int sona_loop_open(void); // the epoll descriptor, -1 on failure
bool sona_loop_watch(int fd, SonaReady ready, void *ctx);
void sona_loop_unwatch(int fd);
int sona_loop_timer(int ms, SonaReady tick, void *ctx); // repeating; its descriptor or -1
void sona_loop_cancel(int timer);
void sona_loop_pump(void); // handles everything ready now, without waiting
void sona_loop_wake(void); // wakes the app's loop, as a new event does

// x11.c: our own connection to the X server, beside Blood UI's.
typedef struct {
    xcb_connection_t *conn; // NULL without an X server
    xcb_screen_t *screen;
    xcb_window_t root;
    xcb_window_t helper;    // never shown: owns and asks for selections
    xcb_timestamp_t time;   // of the newest event that carried one
    uint8_t xfixes;         // the first XFixes event, 0 without XFixes
    bool shape;             // input shapes can be set
    bool wayland;           // a Wayland session, seen through XWayland
    bool composited;        // transparent parts of a window show what is behind
    float scale;            // pixels per point, as Blood UI computes it
} SonaX;
extern SonaX sona_x;

bool sona_x_open(void);
xcb_atom_t sona_atom(const char *name);
void sona_x_dispatch(void); // handles every event that has arrived, without waiting
// Handles events until `done` says so or `ms` pass; true when done.
bool sona_x_wait(bool (*done)(void *ctx), void *ctx, int ms);
// A property's value, to free; NULL when absent. `len` is in bytes.
void *sona_x_property(xcb_window_t window, xcb_atom_t property, xcb_atom_t type, size_t *len);
xcb_timestamp_t sona_x_now(void); // a current server time, for taking selections
// A 32-bit true-colour visual, for windows whose empty parts show what is behind; 0 without one.
xcb_visualid_t sona_x_argb_visual(void);
void sona_x_message(xcb_window_t to, xcb_window_t about, xcb_atom_t type, const uint32_t data[5], uint32_t mask);

// window.c: Blood UI's island window.
void sona_gl_hide(void); // keeps OpenGL from starting, until the window is up
xcb_window_t sona_window_island(void); // 0 before it is found
// The hit box in root pixels, `pad` points bigger on the sides and below. False when unknown.
bool sona_window_hit_box(float pad_w, float pad_h, int *x, int *y, int *w, int *h);
uint32_t sona_window_hit_flags(void); // SONA_HIT_*
void sona_window_event(const xcb_generic_event_t *event);
void sona_window_take_focus(void); // gives the island the keyboard, and waits for it
bool sona_window_frame(int *x, int *y, int *w, int *h); // the island's window, on screen
// The picture the window shows there, `width` by `height` BGRA pixels, see-through around the
// island. False without a compositor, which is what keeps a window's picture however it is covered.
bool sona_window_copy(int width, int height, uint32_t *pixels);
bool sona_window_viewable(void); // the island's window is on screen
void sona_window_dress(xcb_window_t window); // told the window manager as the island's is
void sona_window_accept_keys(xcb_window_t window, bool accept); // whether it is for typing into
bool sona_window_shown(void);    // the island is there: its window, or the stand-in for it
bool sona_window_pointer_over(void); // the pointer is on the island
// Tells Blood UI where the pointer is. It learns that from motion alone, so a window appearing
// under a still pointer would never hear of it leaving.
void sona_window_report_pointer(void);
// Blood UI is about to close the island's window: the next one is found and set up afresh.
void sona_window_release(void);
void sona_window_raise(xcb_window_t window); // back on top, now and then

// figures.c: lets go of the font a stand-in writes figures with.
void sona_figures_forget(void);

// standin.c: the island while its window is closed.
void sona_standin_event(const xcb_generic_event_t *event);
bool sona_standin_up(void);
// As sona_window_hit_box, for the stand-in. False when there is none.
bool sona_standin_box(float pad_w, float pad_h, int *x, int *y, int *w, int *h);

// hotkeys.c
void sona_hotkeys_init(void);
void sona_hotkeys_event(const xcb_generic_event_t *event);
// The name X gives the key of a stored shortcut key, such as "space" or "j". 0 when unknown.
uint32_t sona_keysym_of(const char *key);

// clipboard.c
void sona_clipboard_init(void);
void sona_clipboard_focused(void); // the island has the keyboard: a refused read can be retried
void sona_clipboard_event(const xcb_generic_event_t *event);

// dnd.c
void sona_dnd_init(void);
void sona_dnd_event(const xcb_generic_event_t *event);
void sona_dnd_moved(void); // the hit box changed
bool sona_dnd_active(void); // a drop window of ours is up

// process.c: other programs, started the way a desktop starts them.
bool sona_spawn(char *const argv[]);                      // detached, never waited for
pid_t sona_spawn_piped(char *const argv[], int *out_fd);  // its stdout to `out_fd`; -1 on failure
bool sona_program(const char *name);                      // whether `name` is on PATH

// files.c
void sona_drops_set(const char *dir);
const char *sona_drops_dir(void);
// drops/<random>/<name>, its folder made; to free, or NULL.
char *sona_drop_path(const char *name);
// The path of a file:// URI on this machine, to free; NULL for anything else.
char *sona_uri_path(const char *uri, size_t len);
char *sona_path_uri(const char *path); // to free
// A regular file of at most `max` bytes, to free; NULL otherwise.
uint8_t *sona_read_file(const char *path, size_t max, size_t *len);
// Writes a file whole or not at all.
bool sona_write_file(const char *path, const uint8_t *data, size_t len);
bool sona_make_dirs(const char *dir);

// tray.c, portal.c
void sona_tray_init(void);
void sona_portal_init(void);
// Asks the desktop's file chooser for files for `zone` ("shelf", "airdrop" or "agent"); false
// when there is no portal for it.
bool sona_portal_choose(const char *zone);
// Whether the desktop's portal handles the global shortcuts.
bool sona_portal_shortcuts(void);
// The keys it gave `slot`, or NULL.
const char *sona_portal_trigger(uint32_t slot);
// A slot's keys changed: they are offered to the desktop.
void sona_portal_prefer(uint32_t slot, uint32_t mods, const char *key);

// instance.c
void sona_instance_listen(void); // takes commands from later copies of the app

#endif
