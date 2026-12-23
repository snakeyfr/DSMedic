// DS Medic - unpacks "deflate" data (RFC 1951). Small rather than fast: it
// reads the codes bit by bit.
// SPDX-License-Identifier: MIT
#include "inflate.h"

#include <string.h>

typedef struct
{
    const uint8_t *in;
    size_t inlen, at;
    uint8_t *out;
    size_t outlen, n;
    uint32_t bits;
    int nbits;
    bool bad;
} state;

// How many codes there are of each length, and the symbols in the codes' order.
typedef struct
{
    uint16_t count[16];
    uint16_t symbol[288];
} huffman;

static unsigned take(state *s, int n)
{
    while (s->nbits < n)
    {
        if (s->at == s->inlen)
        {
            s->bad = true;
            return 0;
        }
        s->bits |= (uint32_t)s->in[s->at++] << s->nbits;
        s->nbits += 8;
    }
    unsigned v = s->bits & ((1u << n) - 1);
    s->bits >>= n;
    s->nbits -= n;
    return v;
}

static int decode(state *s, const huffman *h)
{
    int code = 0, first = 0, index = 0;
    for (int len = 1; len < 16; len++)
    {
        code |= (int)take(s, 1);
        int count = h->count[len];
        if (code - count < first)
            return h->symbol[index + (code - first)];
        index += count;
        first = (first + count) << 1;
        code <<= 1;
    }
    s->bad = true;
    return 0;
}

static void build(huffman *h, const uint8_t *length, int n)
{
    uint16_t at[16];
    memset(h, 0, sizeof(*h));
    for (int i = 0; i < n; i++)
        h->count[length[i]]++;
    h->count[0] = 0;
    at[1] = 0;
    for (int len = 1; len < 15; len++)
        at[len + 1] = (uint16_t)(at[len] + h->count[len]);
    for (int i = 0; i < n; i++)
        if (length[i])
            h->symbol[at[length[i]]++] = (uint16_t)i;
}

static void codes(state *s, const huffman *lit, const huffman *dist)
{
    static const uint16_t k_len[29] = { 3,  4,  5,  6,  7,  8,  9,  10, 11,  13,  15,  17,  19,  23, 27,
                                        31, 35, 43, 51, 59, 67, 83, 99, 115, 131, 163, 195, 227, 258 };
    static const uint8_t k_len_more[29] = { 0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 2, 3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0 };
    static const uint16_t k_dist[30] = { 1,   2,   3,   4,   5,   7,    9,    13,   17,   25,   33,   49,   65,    97,    129,
                                         193, 257, 385, 513, 769, 1025, 1537, 2049, 3073, 4097, 6145, 8193, 12289, 16385, 24577 };
    static const uint8_t k_dist_more[30] = { 0, 0, 0, 0, 1, 1, 2, 2,  3,  3,  4,  4,  5,  5,  6,
                                             6, 7, 7, 8, 8, 9, 9, 10, 10, 11, 11, 12, 12, 13, 13 };
    while (!s->bad)
    {
        int c = decode(s, lit);
        if (c == 256)
            return;
        if (c < 256)
        {
            if (s->n == s->outlen)
                s->bad = true;
            else if (!s->bad)
                s->out[s->n++] = (uint8_t)c;
            continue;
        }
        c -= 257;
        if (c >= 29)
            break;
        size_t len = k_len[c] + take(s, k_len_more[c]);
        int d = decode(s, dist);
        if (d >= 30)
            break;
        size_t back = k_dist[d] + take(s, k_dist_more[d]);
        if (s->bad || back > s->n || len > s->outlen - s->n)
            break;
        for (; len; len--, s->n++)
            s->out[s->n] = s->out[s->n - back];
    }
    s->bad = true;
}

bool dm_inflate(const uint8_t *in, size_t inlen, uint8_t *out, size_t outlen)
{
    static huffman lit, dist; // about 1.2 KB: too much for a small stack
    static const uint8_t k_order[19] = { 16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15 };
    uint8_t length[320];
    state s = { .in = in, .inlen = inlen, .out = out, .outlen = outlen };
    bool last = false;
    while (!last && !s.bad)
    {
        last = take(&s, 1);
        unsigned type = take(&s, 2);
        if (type == 0) // stored as it is
        {
            s.bits = 0;
            s.nbits = 0;
            if (s.inlen - s.at < 4)
                return false;
            size_t n = in[s.at] | (size_t)in[s.at + 1] << 8;
            s.at += 4;
            if (n > s.inlen - s.at || n > s.outlen - s.n)
                return false;
            memcpy(out + s.n, in + s.at, n);
            s.at += n;
            s.n += n;
            continue;
        }
        if (type == 3)
            return false;
        if (type == 1) // the codes that everybody knows
        {
            memset(length, 8, 144);
            memset(length + 144, 9, 112);
            memset(length + 256, 7, 24);
            memset(length + 280, 8, 8);
            build(&lit, length, 288);
            memset(length, 5, 30);
            build(&dist, length, 30);
        }
        else // its own codes, themselves packed
        {
            int nlit = (int)take(&s, 5) + 257, ndist = (int)take(&s, 5) + 1, ncode = (int)take(&s, 4) + 4;
            if (nlit > 286 || ndist > 30)
                return false;
            memset(length, 0, 19);
            for (int i = 0; i < ncode; i++)
                length[k_order[i]] = (uint8_t)take(&s, 3);
            build(&lit, length, 19);
            for (int i = 0; i < nlit + ndist && !s.bad;)
            {
                int c = decode(&s, &lit), times = 1;
                uint8_t v = 0;
                if (c < 16)
                    v = (uint8_t)c;
                else if (c == 16)
                {
                    if (i == 0)
                        return false;
                    v = length[i - 1];
                    times = 3 + (int)take(&s, 2);
                }
                else
                    times = c == 17 ? 3 + (int)take(&s, 3) : 11 + (int)take(&s, 7);
                if (i + times > nlit + ndist)
                    return false;
                while (times--)
                    length[i++] = v;
            }
            if (s.bad)
                return false;
            build(&dist, length + nlit, ndist);
            build(&lit, length, nlit);
        }
        codes(&s, &lit, &dist);
        // codes() ends well only at the end-of-block code
        if (s.bad)
            return false;
    }
    return !s.bad && s.n == outlen;
}
