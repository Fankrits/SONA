#include "linux.h"

#include <stdlib.h>
#include <string.h>

#include "selection.h"

#define ANSWER_MAX (20u << 20)
#define PROPERTY "SONA_SELECTION"

void sona_selection_clear(SonaAnswer *answer) {
    free(answer->data);
    memset(answer, 0, sizeof *answer);
}

void sona_selection_ask(SonaAnswer *answer, xcb_window_t window, xcb_atom_t selection, xcb_atom_t target,
                        xcb_timestamp_t time) {
    sona_selection_clear(answer);
    answer->asked = true;
    answer->target = target;
    answer->time = time;
    xcb_atom_t property = sona_atom(PROPERTY);
    xcb_delete_property(sona_x.conn, window, property);
    xcb_convert_selection(sona_x.conn, window, selection, target, property, time);
}

static bool append(SonaAnswer *answer, const void *bytes, size_t len) {
    if (answer->len + len > ANSWER_MAX) return false;
    uint8_t *grown = realloc(answer->data, answer->len + len + 1);
    if (!grown) return false;
    answer->data = grown;
    memcpy(grown + answer->len, bytes, len);
    answer->len += len;
    grown[answer->len] = 0;
    return true;
}

// Reads, and with it deletes, the property the owner wrote: the whole answer, or one piece of an
// INCR transfer, the last of which is empty.
static void read_piece(SonaAnswer *answer, xcb_window_t window) {
    size_t before = answer->len;
    uint32_t offset = 0;
    for (;;) {
        xcb_get_property_reply_t *reply = xcb_get_property_reply(
            sona_x.conn, xcb_get_property(sona_x.conn, 1, window, sona_atom(PROPERTY), XCB_GET_PROPERTY_TYPE_ANY,
                                          offset, 1 << 16), NULL);
        if (!reply) {
            answer->failed = true;
            return;
        }
        if (reply->type == sona_atom("INCR") && !answer->incr) {
            answer->incr = true; // this read deleted it, which asks for the first piece
            free(reply);
            return;
        }
        int size = xcb_get_property_value_length(reply);
        bool fits = append(answer, xcb_get_property_value(reply), (size_t)size);
        uint32_t left = reply->bytes_after;
        free(reply);
        if (!fits) {
            answer->failed = true;
            return;
        }
        if (!left) break;
        offset += (uint32_t)size / 4;
    }
    if (!answer->incr || answer->len == before) answer->done = true;
}

bool sona_selection_event(SonaAnswer *answer, xcb_window_t window, const xcb_generic_event_t *event) {
    if (!answer->asked || answer->done || answer->failed) return false;
    switch (event->response_type & 0x7f) {
    case XCB_SELECTION_NOTIFY: {
        const xcb_selection_notify_event_t *notify = (const void *)event;
        if (notify->requestor != window || notify->target != answer->target || notify->time != answer->time) {
            return false;
        }
        if (notify->property == XCB_ATOM_NONE) {
            answer->failed = true;
        } else {
            read_piece(answer, window);
        }
        break;
    }
    case XCB_PROPERTY_NOTIFY: {
        const xcb_property_notify_event_t *property = (const void *)event;
        if (!answer->incr || property->window != window || property->atom != sona_atom(PROPERTY) ||
            property->state != XCB_PROPERTY_NEW_VALUE) return false;
        read_piece(answer, window);
        break;
    }
    default:
        return false;
    }
    return answer->done || answer->failed;
}
