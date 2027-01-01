#include "commands.h"

#include <string.h>

#include "../sona.h"
#include "events.h"

const char *sona_slot_word(uint32_t slot) {
    static const char *const words[SONA_SLOTS] = { "search", "agent", "send-agent", "clipboard" };
    return slot >= 1 && slot <= SONA_SLOTS ? words[slot - 1] : NULL;
}

void sona_command(const char *word) {
    for (uint32_t slot = 1; slot <= SONA_SLOTS; slot++) {
        if (strcmp(word, sona_slot_word(slot)) == 0) {
            sona_event("hotkey", word);
            return;
        }
    }
    if (strcmp(word, "settings") == 0 || strcmp(word, "show") == 0) {
        sona_event("menu", "settings");
    } else if (strcmp(word, "quit") == 0) {
        sona_event("menu", "quit");
    }
}
