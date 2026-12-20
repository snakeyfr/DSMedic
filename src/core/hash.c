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

    uint32_t a = h[0], b = h[1], c = h[2], d = h[3], e = h[4];
    for (int i = 0; i < 80; i++)
    {
        uint32_t f, k;
        if (i < 20)
        {
            f = (b & c) | (~b & d);
            k = 0x5A827999;
        }
        else if (i < 40)
        {
            f = b ^ c ^ d;
            k = 0x6ED9EBA1;
        }
        else if (i < 60)
        {
            f = (b & c) | (b & d) | (c & d);
            k = 0x8F1BBCDC;
        }
        else
        {
            f = b ^ c ^ d;
            k = 0xCA62C1D6;
        }
        uint32_t t = ROL32(a, 5) + f + e + k + w[i];
        e = d;
        d = c;
        c = ROL32(b, 30);
        b = a;
        a = t;
    }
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
