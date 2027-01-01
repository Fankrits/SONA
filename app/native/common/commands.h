// The words the app is commanded by: from the global shortcuts, and from a second start such as
// `sona --search`, which hands its word to the running app.
#ifndef SONA_COMMANDS_H
#define SONA_COMMANDS_H

#include <stdint.h>

// The word of a shortcut slot (1 to SONA_SLOTS), or NULL.
const char *sona_slot_word(uint32_t slot);
// Adds the event for `search`, `agent`, `send-agent`, `clipboard`, `settings`, `show` or `quit`.
void sona_command(const char *word);

#endif
