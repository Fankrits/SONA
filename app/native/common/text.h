// Small helpers for the text that crosses the C boundary.
#ifndef SONA_TEXT_H
#define SONA_TEXT_H

#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

// A NUL-terminated copy of Blood's bytes, or NULL when they hold a NUL of their own.
static inline char *sona_text(const uint8_t *bytes, size_t len) {
    if (len && memchr(bytes, 0, len)) return NULL;
    char *out = malloc(len + 1);
    if (!out) return NULL;
    if (len) memcpy(out, bytes, len);
    out[len] = '\0';
    return out;
}

static inline int sona_starts(const char *text, const char *prefix) {
    return strncmp(text, prefix, strlen(prefix)) == 0;
}

static inline int sona_ends(const char *text, const char *suffix) {
    size_t t = strlen(text), s = strlen(suffix);
    return t >= s && strcmp(text + t - s, suffix) == 0;
}

static inline int sona_is_space(char c) {
    return c == ' ' || c == '\t' || c == '\r' || c == '\n' || c == '\v' || c == '\f';
}

// Whether text copied beside a picture is only its address, or nothing: then a paste means the
// picture. Anything else is text of its own.
static inline int sona_is_address_only(const char *text) {
    while (sona_is_space(*text)) text++;
    size_t len = strlen(text);
    while (len && sona_is_space(text[len - 1])) len--;
    if (!len) return 1;
    for (size_t i = 0; i < len; i++) {
        if (sona_is_space(text[i])) return 0;
    }
    size_t scheme = 0;
    if (len > 7 && strncmp(text, "http://", 7) == 0) scheme = 7;
    if (len > 8 && strncmp(text, "https://", 8) == 0) scheme = 8;
    return scheme && text[scheme] != '/';
}

#endif
