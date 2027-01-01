// What the native side has to tell the app, oldest first. An event is a list of fields separated
// by NUL bytes (see core/native.blood), as a path may hold any other character. Only the app's
// main thread uses the queue.
#ifndef SONA_EVENTS_H
#define SONA_EVENTS_H

#include <stddef.h>
#include <stdint.h>

// More files than this in one event are left out.
#define SONA_MAX_PATHS 256

// Adds an event of `kind` and, unless NULL, `arg`.
void sona_event(const char *kind, const char *arg);
// Adds an event of `kind`, `arg` and each of the `count` paths.
void sona_event_paths(const char *kind, const char *arg, char *const *paths, size_t count);
// Copies the oldest event into `out` and drops it: its length, or 0 when none waits. One that
// does not fit is dropped.
size_t sona_events_pop(uint8_t *out, size_t cap);
int sona_events_empty(void);
// Calls `wake` after each event is added.
void sona_events_on_push(void (*wake)(void));

#endif
