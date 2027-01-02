// What only Linux does, answered for macOS and Windows: the stand-in for the island's window
// (app/rest.blood), which stays open here, and the watch for media players.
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

// The helper itself hears of players here, so it runs whenever music is on.
uint32_t sona_media_players(uint32_t on) { return on; }
