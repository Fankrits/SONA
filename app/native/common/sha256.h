// SHA-256, for naming a copied picture after its contents (FIPS 180-4).
#ifndef SONA_SHA256_H
#define SONA_SHA256_H

#include <stddef.h>
#include <stdint.h>

void sona_sha256(const uint8_t *data, size_t len, uint8_t digest[32]);
// The first 16 bytes of the digest in hex, as the macOS side names pictures: 33 bytes with the NUL.
void sona_picture_name(const uint8_t *data, size_t len, char name[33]);

#endif
