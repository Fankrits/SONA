// For the systems with no stand-in for the island's window (app/rest.blood), which keep it open:
// macOS and Windows.
#include "../sona.h"

uint32_t sona_standin_supported(void) { return 0; }

uint32_t sona_standin_show(float w, float h, float ear, float top, float bottom, uint32_t border) {
    (void)w;
    (void)h;
    (void)ear;
    (void)top;
    (void)bottom;
    (void)border;
    return 0;
}

void sona_standin_retire(void) {}

void sona_standin_wait(uint32_t ms) { (void)ms; }
