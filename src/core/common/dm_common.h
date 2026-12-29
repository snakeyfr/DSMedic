// DS Medic - common definitions shared by every module.
// SPDX-License-Identifier: MIT
#ifndef DM_COMMON_H
#define DM_COMMON_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#define DM_VERSION_STR "2.0.0"
// Goes up whenever this version is built again for others to use, also as a beta. DS Medic compares the full number,
// so 1.4.0.2 is an update for a copy of 1.4.0 that was built before it.
#define DM_BUILD "1"
#define DM_VERSION_FULL DM_VERSION_STR "." DM_BUILD
#define DM_APP_NAME "DS Medic"
// The project's page, for QR codes a phone opens (releases, feedback). A fork
// puts its own here.
#ifndef DM_PROJECT_URL
#define DM_PROJECT_URL "https://github.com/snakeyfr/DSMedic"
#endif

#define DM_ARRAY_LEN(a) (sizeof(a) / sizeof((a)[0]))
#define DM_MIN(a, b) ((a) < (b) ? (a) : (b))
#define DM_MAX(a, b) ((a) > (b) ? (a) : (b))
#define DM_CLAMP(v, lo, hi) ((v) < (lo) ? (lo) : ((v) > (hi) ? (hi) : (v)))

#if defined(__GNUC__)
#define DM_PRINTF(fmt_idx, arg_idx) __attribute__((format(printf, fmt_idx, arg_idx)))
#else
#define DM_PRINTF(fmt_idx, arg_idx)
#endif

static inline uint16_t dm_rd16le(const void *p)
{
    const uint8_t *b = (const uint8_t *)p;
    return (uint16_t)(b[0] | (b[1] << 8));
}
static inline uint32_t dm_rd32le(const void *p)
{
    const uint8_t *b = (const uint8_t *)p;
    return (uint32_t)b[0] | ((uint32_t)b[1] << 8) | ((uint32_t)b[2] << 16) | ((uint32_t)b[3] << 24);
}
static inline uint16_t dm_rd16be(const void *p)
{
    const uint8_t *b = (const uint8_t *)p;
    return (uint16_t)((b[0] << 8) | b[1]);
}
static inline uint32_t dm_rd32be(const void *p)
{
    const uint8_t *b = (const uint8_t *)p;
    return ((uint32_t)b[0] << 24) | ((uint32_t)b[1] << 16) | ((uint32_t)b[2] << 8) | (uint32_t)b[3];
}
static inline uint64_t dm_rd64be(const void *p)
{
    const uint8_t *b = (const uint8_t *)p;
    return ((uint64_t)dm_rd32be(b) << 32) | (uint64_t)dm_rd32be(b + 4);
}
static inline void dm_wr16le(void *p, uint16_t v)
{
    uint8_t *b = (uint8_t *)p;
    b[0] = (uint8_t)v;
    b[1] = (uint8_t)(v >> 8);
}
static inline void dm_wr32le(void *p, uint32_t v)
{
    uint8_t *b = (uint8_t *)p;
    b[0] = (uint8_t)v;
    b[1] = (uint8_t)(v >> 8);
    b[2] = (uint8_t)(v >> 16);
    b[3] = (uint8_t)(v >> 24);
}
static inline void dm_wr32be(void *p, uint32_t v)
{
    uint8_t *b = (uint8_t *)p;
    b[0] = (uint8_t)(v >> 24);
    b[1] = (uint8_t)(v >> 16);
    b[2] = (uint8_t)(v >> 8);
    b[3] = (uint8_t)v;
}

static inline unsigned dm_bcd2bin(uint8_t v)
{
    return (unsigned)((v >> 4) * 10 + (v & 0xF));
}
static inline bool dm_bcd_valid(uint8_t v)
{
    return ((v >> 4) <= 9) && ((v & 0xF) <= 9);
}

// A minimal block device (512-byte sectors). Used for NAND, the DSi SD
// card, DLDI devices and disk images in the host tests. The diagnostics only
// ever read; 'write' is set only on the devices handed to the repair engine
// (repair.c), which writes inside a journalled, verified transaction.
typedef struct dm_blockdev
{
    bool (*read)(void *ctx, uint32_t sector, uint32_t count, void *buf);
    void *ctx;
    uint32_t num_sectors; // 0 = unknown
    bool (*write)(void *ctx, uint32_t sector, uint32_t count, const void *buf); // NULL = read-only
} dm_blockdev;

static inline bool dm_bd_read(const dm_blockdev *bd, uint32_t sector, uint32_t count, void *buf)
{
    if (bd == NULL || bd->read == NULL)
        return false;
    return bd->read(bd->ctx, sector, count, buf);
}

static inline bool dm_bd_write(const dm_blockdev *bd, uint32_t sector, uint32_t count, const void *buf)
{
    if (bd == NULL || bd->write == NULL)
        return false;
    return bd->write(bd->ctx, sector, count, buf);
}

// Monotonic microsecond clock, provided by the platform layer.
uint64_t dm_time_us(void);

// The next random number after x, never 0 when x is not 0. For tests that need the same "random" numbers twice. George
// Marsaglia, "Xorshift RNGs" (https://doi.org/10.18637/jss.v008.i14), with his shifts of 13, 17 and 5.
static inline uint32_t dm_next_random(uint32_t x)
{
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    return x;
}

// Format helpers (all write NUL-terminated strings).
void dm_fmt_size(char *out, size_t outlen, uint64_t bytes);       // "31.9 GB"
void dm_fmt_mac(char *out, size_t outlen, const uint8_t mac[6], bool mask);
void dm_fmt_tenths(char *out, size_t outlen, int32_t v10, bool plus); // -5 -> "-0.5"; plus: "+0.3"
size_t dm_strlcpy(char *dst, const char *src, size_t size);
static inline char dm_lower(char c)
{
    return (c >= 'A' && c <= 'Z') ? (char)(c - 'A' + 'a') : c;
}
// Whether all n bytes are v: 0xFF is erased flash memory, 0x00 a blank sector.
static inline bool dm_all_bytes(const uint8_t *p, size_t n, uint8_t v)
{
    for (size_t i = 0; i < n; i++)
        if (p[i] != v)
            return false;
    return true;
}
void dm_utf16_to_ascii(char *out, size_t outlen, const uint8_t *utf16le, size_t nchars);
bool dm_is_printable_ascii(const uint8_t *s, size_t n);

#endif // DM_COMMON_H
