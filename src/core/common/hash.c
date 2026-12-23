// DS Medic - hashing primitives (portable C, used on DS and in host tests).
// SPDX-License-Identifier: MIT
#include "hash.h"

uint16_t dm_crc16(uint16_t init, const void *data, size_t len)
{
    const uint8_t *p = (const uint8_t *)data;
    uint32_t crc = init;
    for (size_t i = 0; i < len; i++)
    {
        crc ^= p[i];
        for (int b = 0; b < 8; b++)
            crc = (crc & 1) ? (crc >> 1) ^ 0xA001 : (crc >> 1);
    }
    return (uint16_t)crc;
}

static uint32_t crc32_table[256];
static bool crc32_ready;

static void crc32_init(void)
{
    for (uint32_t i = 0; i < 256; i++)
    {
        uint32_t c = i;
        for (int k = 0; k < 8; k++)
            c = (c & 1) ? 0xEDB88320u ^ (c >> 1) : (c >> 1);
        crc32_table[i] = c;
    }
    crc32_ready = true;
}

uint32_t dm_crc32_update(uint32_t crc, const void *data, size_t len)
{
    if (!crc32_ready)
        crc32_init();
    const uint8_t *p = (const uint8_t *)data;
    crc = ~crc;
    for (size_t i = 0; i < len; i++)
        crc = crc32_table[(crc ^ p[i]) & 0xFF] ^ (crc >> 8);
    return ~crc;
}

// ---------------------------------------------------------------- SHA-1

#define ROL32(v, n) (((v) << (n)) | ((v) >> (32 - (n))))

static void sha1_block(uint32_t h[5], const uint8_t *blk)
{
    uint32_t w[80];
    for (int i = 0; i < 16; i++)
        w[i] = dm_rd32be(blk + i * 4);
    for (int i = 16; i < 80; i++)
        w[i] = ROL32(w[i - 3] ^ w[i - 8] ^ w[i - 14] ^ w[i - 16], 1);

    // 80 rounds, five at a time: instead of moving the five words along, each
    // round gives them other names. A NAND backup hashes 240 MB, so this counts.
#define ROUND(a, b, c, d, e, f, k, wi) (e += ROL32(a, 5) + (f) + (k) + (wi), b = ROL32(b, 30))
#define ROUNDS(from, F, k)                                                                                            \
    for (int i = (from); i < (from) + 20; i += 5)                                                                     \
    {                                                                                                                 \
        ROUND(a, b, c, d, e, F(b, c, d), k, w[i]);                                                                    \
        ROUND(e, a, b, c, d, F(a, b, c), k, w[i + 1]);                                                                \
        ROUND(d, e, a, b, c, F(e, a, b), k, w[i + 2]);                                                                \
        ROUND(c, d, e, a, b, F(d, e, a), k, w[i + 3]);                                                                \
        ROUND(b, c, d, e, a, F(c, d, e), k, w[i + 4]);                                                                \
    }
#define CHOOSE(x, y, z) ((((y) ^ (z)) & (x)) ^ (z))
#define PARITY(x, y, z) ((x) ^ (y) ^ (z))
#define MOST(x, y, z) (((x) & (y)) | (((x) | (y)) & (z)))
    uint32_t a = h[0], b = h[1], c = h[2], d = h[3], e = h[4];
    ROUNDS(0, CHOOSE, 0x5A827999)
    ROUNDS(20, PARITY, 0x6ED9EBA1)
    ROUNDS(40, MOST, 0x8F1BBCDC)
    ROUNDS(60, PARITY, 0xCA62C1D6)
    h[0] += a;
    h[1] += b;
    h[2] += c;
    h[3] += d;
    h[4] += e;
}

void dm_sha1_init(dm_sha1_ctx *c)
{
    c->h[0] = 0x67452301;
    c->h[1] = 0xEFCDAB89;
    c->h[2] = 0x98BADCFE;
    c->h[3] = 0x10325476;
    c->h[4] = 0xC3D2E1F0;
    c->total = 0;
    c->buflen = 0;
}

void dm_sha1_update(dm_sha1_ctx *c, const void *data, size_t len)
{
    const uint8_t *p = (const uint8_t *)data;
    c->total += len;
    if (c->buflen)
    {
        size_t take = 64 - c->buflen;
        if (take > len)
            take = len;
        memcpy(c->buf + c->buflen, p, take);
        c->buflen += (uint32_t)take;
        p += take;
        len -= take;
        if (c->buflen == 64)
        {
            sha1_block(c->h, c->buf);
            c->buflen = 0;
        }
    }
    while (len >= 64)
    {
        sha1_block(c->h, p);
        p += 64;
        len -= 64;
    }
    if (len)
    {
        memcpy(c->buf, p, len);
        c->buflen = (uint32_t)len;
    }
}

void dm_sha1_final(dm_sha1_ctx *c, uint8_t out[20])
{
    uint64_t bits = c->total * 8;
    uint8_t pad = 0x80;
    dm_sha1_update(c, &pad, 1);
    uint8_t zero = 0;
    while (c->buflen != 56)
        dm_sha1_update(c, &zero, 1);
    uint8_t lenb[8];
    for (int i = 0; i < 8; i++)
        lenb[i] = (uint8_t)(bits >> (56 - 8 * i));
    dm_sha1_update(c, lenb, 8);
    for (int i = 0; i < 5; i++)
        dm_wr32be(out + i * 4, c->h[i]);
}

void dm_sha1(const void *data, size_t len, uint8_t out[20])
{
    dm_sha1_ctx c;
    dm_sha1_init(&c);
    dm_sha1_update(&c, data, len);
    dm_sha1_final(&c, out);
}

// ---------------------------------------------------------------------------
// SHA-256 (FIPS 180-4)

static const uint32_t k_sha256[64] = {
    0x428A2F98, 0x71374491, 0xB5C0FBCF, 0xE9B5DBA5, 0x3956C25B, 0x59F111F1, 0x923F82A4, 0xAB1C5ED5,
    0xD807AA98, 0x12835B01, 0x243185BE, 0x550C7DC3, 0x72BE5D74, 0x80DEB1FE, 0x9BDC06A7, 0xC19BF174,
    0xE49B69C1, 0xEFBE4786, 0x0FC19DC6, 0x240CA1CC, 0x2DE92C6F, 0x4A7484AA, 0x5CB0A9DC, 0x76F988DA,
    0x983E5152, 0xA831C66D, 0xB00327C8, 0xBF597FC7, 0xC6E00BF3, 0xD5A79147, 0x06CA6351, 0x14292967,
    0x27B70A85, 0x2E1B2138, 0x4D2C6DFC, 0x53380D13, 0x650A7354, 0x766A0ABB, 0x81C2C92E, 0x92722C85,
    0xA2BFE8A1, 0xA81A664B, 0xC24B8B70, 0xC76C51A3, 0xD192E819, 0xD6990624, 0xF40E3585, 0x106AA070,
    0x19A4C116, 0x1E376C08, 0x2748774C, 0x34B0BCB5, 0x391C0CB3, 0x4ED8AA4A, 0x5B9CCA4F, 0x682E6FF3,
    0x748F82EE, 0x78A5636F, 0x84C87814, 0x8CC70208, 0x90BEFFFA, 0xA4506CEB, 0xBEF9A3F7, 0xC67178F2,
};
#define ROR32(x, n) (((x) >> (n)) | ((x) << (32 - (n))))

static void sha256_block(uint32_t h[8], const uint8_t *p)
{
    uint32_t w[64], v[8];
    for (int i = 0; i < 16; i++)
        w[i] = dm_rd32be(p + i * 4);
    for (int i = 16; i < 64; i++)
    {
        uint32_t a = w[i - 15], b = w[i - 2];
        w[i] = w[i - 16] + (ROR32(a, 7) ^ ROR32(a, 18) ^ (a >> 3)) + w[i - 7] + (ROR32(b, 17) ^ ROR32(b, 19) ^ (b >> 10));
    }
    memcpy(v, h, sizeof(v));
    for (int i = 0; i < 64; i++)
    {
        uint32_t a = v[0], e = v[4];
        uint32_t t1 = v[7] + (ROR32(e, 6) ^ ROR32(e, 11) ^ ROR32(e, 25)) + ((e & v[5]) ^ (~e & v[6])) + k_sha256[i] + w[i];
        uint32_t t2 = (ROR32(a, 2) ^ ROR32(a, 13) ^ ROR32(a, 22)) + ((a & v[1]) ^ (a & v[2]) ^ (v[1] & v[2]));
        memmove(v + 1, v, 7 * sizeof(v[0]));
        v[4] += t1;
        v[0] = t1 + t2;
    }
    for (int i = 0; i < 8; i++)
        h[i] += v[i];
}

void dm_sha256_init(dm_sha256_ctx *c)
{
    static const uint32_t k_start[8] = { 0x6A09E667, 0xBB67AE85, 0x3C6EF372, 0xA54FF53A,
                                         0x510E527F, 0x9B05688C, 0x1F83D9AB, 0x5BE0CD19 };
    memcpy(c->h, k_start, sizeof(c->h));
    c->total = 0;
    c->buflen = 0;
}

void dm_sha256_update(dm_sha256_ctx *c, const void *data, size_t len)
{
    const uint8_t *p = (const uint8_t *)data;
    c->total += len;
    while (len)
    {
        if (!c->buflen && len >= 64)
        {
            sha256_block(c->h, p);
            p += 64;
            len -= 64;
            continue;
        }
        size_t take = DM_MIN(64 - c->buflen, len);
        memcpy(c->buf + c->buflen, p, take);
        c->buflen += (uint32_t)take;
        p += take;
        len -= take;
        if (c->buflen == 64)
        {
            sha256_block(c->h, c->buf);
            c->buflen = 0;
        }
    }
}

void dm_sha256_final(dm_sha256_ctx *c, uint8_t out[32])
{
    static const uint8_t pad[64] = { 0x80 };
    uint64_t bits = c->total * 8;
    uint8_t lenb[8];
    for (int i = 0; i < 8; i++)
        lenb[i] = (uint8_t)(bits >> (56 - 8 * i));
    dm_sha256_update(c, pad, c->buflen < 56 ? 56 - c->buflen : 120 - c->buflen);
    dm_sha256_update(c, lenb, 8);
    for (int i = 0; i < 8; i++)
        dm_wr32be(out + i * 4, c->h[i]);
}
