// Reading an X selection: the owner writes its answer into a property of ours, in pieces when it
// is large (ICCCM INCR). Used for the clipboard and for drops.
#ifndef SONA_SELECTION_H
#define SONA_SELECTION_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <xcb/xcb.h>

typedef struct {
    xcb_atom_t target;
    xcb_timestamp_t time;
    bool asked, incr, done, failed;
    uint8_t *data; // NUL terminated past `len`
    size_t len;
} SonaAnswer;

// Asks the owner of `selection` for `target`, answered to `window`.
void sona_selection_ask(SonaAnswer *answer, xcb_window_t window, xcb_atom_t selection, xcb_atom_t target,
                        xcb_timestamp_t time);
// Feeds an event to the answer asked on `window`; true when it has just finished, done or failed.
bool sona_selection_event(SonaAnswer *answer, xcb_window_t window, const xcb_generic_event_t *event);
void sona_selection_clear(SonaAnswer *answer);

#endif
