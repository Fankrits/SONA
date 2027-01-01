#include "events.h"

#include <stdlib.h>
#include <string.h>

// More than this and the oldest are dropped: the app reads them on every turn of its loop.
#define QUEUE_CAP 256

typedef struct {
    uint8_t *bytes;
    size_t len;
} Event;

static Event queue[QUEUE_CAP];
static size_t head;
static size_t count;
static void (*on_push)(void);

void sona_events_on_push(void (*wake)(void)) { on_push = wake; }

static void push(Event event) {
    if (count == QUEUE_CAP) {
        free(queue[head].bytes);
        head = (head + 1) % QUEUE_CAP;
        count--;
    }
    queue[(head + count) % QUEUE_CAP] = event;
    count++;
    if (on_push) on_push();
}

void sona_event_paths(const char *kind, const char *arg, char *const *paths, size_t n) {
    if (n > SONA_MAX_PATHS) n = SONA_MAX_PATHS;
    size_t len = strlen(kind);
    if (arg) len += 1 + strlen(arg);
    for (size_t i = 0; i < n; i++) len += 1 + strlen(paths[i]);
    Event event = { malloc(len ? len : 1), len };
    if (!event.bytes) return;
    uint8_t *at = event.bytes;
    size_t part = strlen(kind);
    memcpy(at, kind, part);
    at += part;
    if (arg) {
        *at++ = 0;
        part = strlen(arg);
        memcpy(at, arg, part);
        at += part;
    }
    for (size_t i = 0; i < n; i++) {
        *at++ = 0;
        part = strlen(paths[i]);
        memcpy(at, paths[i], part);
        at += part;
    }
    push(event);
}

void sona_event(const char *kind, const char *arg) { sona_event_paths(kind, arg, NULL, 0); }

size_t sona_events_pop(uint8_t *out, size_t cap) {
    while (count > 0) {
        Event event = queue[head];
        head = (head + 1) % QUEUE_CAP;
        count--;
        size_t len = 0;
        if (event.len <= cap) {
            memcpy(out, event.bytes, event.len);
            len = event.len;
        }
        free(event.bytes);
        if (len) return len;
    }
    return 0;
}

int sona_events_empty(void) { return count == 0; }
