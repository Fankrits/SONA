// What only Linux does, answered for macOS and Windows: the stand-in for the island's window
// (app/rest.blood), which stays open here, and the watch for media players.
#include "../sona.h"

uint32_t sona_standin_supported(void) { return 0; }

uint32_t sona_standin_show(float w, float h, float ear, float top, float bottom, uint32_t border, uint32_t copy) {
    (void)w;
    (void)h;
    (void)ear;
    (void)top;
    (void)bottom;
    (void)border;
    (void)copy;
    return 0;
}

void sona_standin_paint(uint32_t x, uint32_t y, uint32_t w, uint32_t h, const uint8_t *rgba, size_t len) {
    (void)x;
    (void)y;
    (void)w;
    (void)h;
    (void)rgba;
    (void)len;
}

void sona_standin_figures(const uint8_t *text, size_t len, float right, float middle, float size, uint8_t shade) {
    (void)text;
    (void)len;
    (void)right;
    (void)middle;
    (void)size;
    (void)shade;
}

void sona_standin_retire(void) {}

void sona_standin_wait(uint32_t ms) { (void)ms; }

// The helper itself hears of players here, so it runs whenever music is on.
uint32_t sona_media_players(uint32_t on) { return on; }
