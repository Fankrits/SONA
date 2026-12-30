#include "sound.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

#define PI 3.14159265358979323846
#define RATE 44100
#define SAMPLES (RATE * 7 / 10) // 0.7 s

static uint8_t *wav;

static void put32(uint8_t *at, uint32_t value) {
    for (int i = 0; i < 4; i++) at[i] = (uint8_t)(value >> (8 * i));
}

static void put16(uint8_t *at, uint16_t value) {
    at[0] = (uint8_t)value;
    at[1] = (uint8_t)(value >> 8);
}

// One struck tone from `start` seconds: the note and a quieter overtone, fading out.
static double tone(double t, double start, double hz) {
    if (t < start) return 0.0;
    double since = t - start;
    double attack = since < 0.004 ? since / 0.004 : 1.0;
    double body = sin(2.0 * PI * hz * since) + 0.3 * sin(2.0 * PI * hz * 2.76 * since);
    return attack * body * exp(-since * 6.0);
}

const uint8_t *sona_chime_wav(size_t *len) {
    size_t data = SAMPLES * 2;
    *len = 44 + data;
    if (wav) return wav;
    uint8_t *out = malloc(44 + data);
    if (!out) return NULL;
    memcpy(out, "RIFF", 4);
    put32(out + 4, (uint32_t)(36 + data));
    memcpy(out + 8, "WAVEfmt ", 8);
    put32(out + 16, 16);
    put16(out + 20, 1); // PCM
    put16(out + 22, 1); // mono
    put32(out + 24, RATE);
    put32(out + 28, RATE * 2);
    put16(out + 32, 2);
    put16(out + 34, 16);
    memcpy(out + 36, "data", 4);
    put32(out + 40, (uint32_t)data);
    for (size_t i = 0; i < SAMPLES; i++) {
        double t = (double)i / RATE;
        double v = 0.28 * tone(t, 0.0, 1318.5) + 0.28 * tone(t, 0.16, 1760.0);
        if (v > 1.0) v = 1.0;
        if (v < -1.0) v = -1.0;
        put16(out + 44 + 2 * i, (uint16_t)(int16_t)lrint(v * 32767.0));
    }
    wav = out;
    return wav;
}
