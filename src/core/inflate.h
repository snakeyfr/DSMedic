// DS Medic - unpacks "deflate" data (RFC 1951) that is built into the program.
// SPDX-License-Identifier: MIT
#ifndef DM_INFLATE_H
#define DM_INFLATE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

// Returns whether in holds exactly outlen bytes, unpacked to out.
bool dm_inflate(const uint8_t *in, size_t inlen, uint8_t *out, size_t outlen);

#endif
