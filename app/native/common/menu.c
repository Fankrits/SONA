#include "menu.h"

#include <stddef.h>

#include "../sona.h"

int sona_menu_items(uint32_t flags, SonaMenuItem out[SONA_MENU_CAP]) {
    int count = 0;
#define ADD(id, label, word, enabled) out[count++] = (SonaMenuItem){ id, label, word, enabled }
    ADD(1, "Agent Chat", "agent", true);
    ADD(2, "Send Clipboard to Agent", "send-agent", true);
    ADD(3, "Search", "search", true);
    if (flags & SONA_MENU_SHELF) {
        ADD(4, "Show File Shelf", "shelf", true);
        ADD(5, "Add Files\xe2\x80\xa6", "add", true);
        ADD(6, "Clear Shelf", "clear", (flags & SONA_MENU_FILES) != 0);
        ADD(20, NULL, NULL, true);
    }
    ADD(7, "Settings\xe2\x80\xa6", "settings", true);
    if (flags & SONA_MENU_UPDATER) ADD(8, "Check for Updates\xe2\x80\xa6", "updates", true);
    ADD(9, "About SONA", "about", true);
    ADD(21, NULL, NULL, true);
    ADD(10, "Quit SONA", "quit", true);
#undef ADD
    return count;
}
