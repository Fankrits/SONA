// The timer's chime, made in memory so no sound file has to ship: two soft tones, one after
// the other, as a 16-bit mono WAV file.
#ifndef SONA_SOUND_H
#define SONA_SOUND_H

#include <stddef.h>
#include <stdint.h>

// The WAV file, made on the first call and kept; NULL when there is no memory.
const uint8_t *sona_chime_wav(size_t *len);

#endif
