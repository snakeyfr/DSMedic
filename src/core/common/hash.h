// DS Medic - CRC16 (NDS BIOS / firmware flavour), CRC32, SHA-1 and SHA-256.
// SPDX-License-Identifier: MIT
#ifndef DM_HASH_H
#define DM_HASH_H

#include "dm_common.h"

// Reflected CRC-16, polynomial 0xA001. This is the algorithm the DS BIOS
// (swiCRC16) and the firmware use. init=0xFFFF for user settings, 0 for Wi-Fi.
uint16_t dm_crc16(uint16_t init, const void *data, size_t len);

// Standard CRC-32 (IEEE, reflected, as used by zlib/PNG).
uint32_t dm_crc32_update(uint32_t crc, const void *data, size_t len);
static inline uint32_t dm_crc32(const void *data, size_t len)
{
    return dm_crc32_update(0, data, len);
}

typedef struct
{
    uint32_t h[5];
    uint64_t total;
    uint8_t buf[64];
    uint32_t buflen;
} dm_sha1_ctx;

void dm_sha1_init(dm_sha1_ctx *c);
void dm_sha1_update(dm_sha1_ctx *c, const void *data, size_t len);
void dm_sha1_final(dm_sha1_ctx *c, uint8_t out[20]);
void dm_sha1(const void *data, size_t len, uint8_t out[20]);

// SHA-256 (File Check: GitHub lists it for every download).
typedef struct
{
    uint32_t h[8];
    uint64_t total;
    uint8_t buf[64];
    uint32_t buflen;
} dm_sha256_ctx;

void dm_sha256_init(dm_sha256_ctx *c);
void dm_sha256_update(dm_sha256_ctx *c, const void *data, size_t len);
void dm_sha256_final(dm_sha256_ctx *c, uint8_t out[32]);

#endif // DM_HASH_H
