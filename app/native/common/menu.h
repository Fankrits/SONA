// The tray menu of Linux and Windows: the same entries, in the same order, as the macOS menu
// (app/native/desktop_mac.m), which alone has AirDrop.
#ifndef SONA_TRAY_MENU_H
#define SONA_TRAY_MENU_H

#include <stdbool.h>
#include <stdint.h>

#define SONA_MENU_CAP 16

typedef struct {
    int32_t id;        // the same for an entry whatever else shows; never 0
    const char *label; // UTF-8; NULL for a separator
    const char *word;  // of the `menu` event
    bool enabled;
} SonaMenuItem;

// The entries for SONA_MENU_* `flags`: how many.
int sona_menu_items(uint32_t flags, SonaMenuItem out[SONA_MENU_CAP]);

#endif
