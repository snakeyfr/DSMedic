// DS Medic - QR code encoder (byte mode, versions 1-15, ECC level L or M).
//
// Follows ISO/IEC 18004: data bits, Reed-Solomon codes over GF(256) with
// the polynomial 0x11D, block interleaving, function patterns, the zigzag
// placement and the eight masks scored by the standard's penalty rules.
// SPDX-License-Identifier: MIT
#include "qr.h"

#include <stdlib.h>
#include <string.h>

// Error correction codewords per block, and blocks, for versions 1-15
// (index 0 unused). Row 0 is level L, row 1 level M.
static const uint8_t k_ecc_len[2][DM_QR_MAX_VERSION + 1] = {
    { 0, 7, 10, 15, 20, 26, 18, 20, 24, 30, 18, 20, 24, 26, 30, 22 },
    { 0, 10, 16, 26, 18, 24, 16, 18, 22, 22, 26, 30, 22, 22, 24, 24 },
};
static const uint8_t k_blocks[2][DM_QR_MAX_VERSION + 1] = {
    { 0, 1, 1, 1, 1, 1, 2, 2, 2, 2, 4, 4, 4, 4, 4, 6 },
    { 0, 1, 1, 1, 2, 2, 4, 4, 4, 5, 5, 5, 8, 9, 9, 10 },
};

#define MAX_RAW 655 // codewords in a version 15 symbol
#define MAX_BLOCKS 10
#define MAX_ECC 30

// Modules left for data and error correction once the function patterns
// are placed, remainder bits included.
static int raw_modules(int ver)
{
    int r = (16 * ver + 128) * ver + 64;
    if (ver >= 2)
    {
        int n = ver / 7 + 2;
        r -= (25 * n - 10) * n - 55;
        if (ver >= 7)
            r -= 36;
    }
    return r;
}

static int data_codewords(int ver, int ecc)
{
    return raw_modules(ver) / 8 - k_ecc_len[ecc][ver] * k_blocks[ecc][ver];
}

int dm_qr_capacity(int version, int ecc)
{
    if (version < 1 || version > DM_QR_MAX_VERSION || (ecc != DM_QR_ECC_L && ecc != DM_QR_ECC_M))
        return 0;
    int bits = data_codewords(version, ecc) * 8 - 4 - (version < 10 ? 8 : 16);
    return bits / 8;
}

// ---- Reed-Solomon ---------------------------------------------------------

static uint8_t gf_mul(uint8_t x, uint8_t y)
{
    int z = 0;
    for (int i = 7; i >= 0; i--)
    {
        z = (z << 1) ^ ((z >> 7) * 0x11D);
        z ^= ((y >> i) & 1) * x;
    }
    return (uint8_t)z;
}

// Generator polynomial of the given degree, highest term left out.
static void rs_divisor(int degree, uint8_t *res)
{
    memset(res, 0, (size_t)degree);
    res[degree - 1] = 1;
    uint8_t root = 1;
    for (int i = 0; i < degree; i++)
    {
        for (int j = 0; j < degree; j++)
        {
            res[j] = gf_mul(res[j], root);
            if (j + 1 < degree)
                res[j] ^= res[j + 1];
        }
        root = gf_mul(root, 0x02);
    }
}

static void rs_remainder(const uint8_t *data, int len, const uint8_t *div, int degree, uint8_t *res)
{
    memset(res, 0, (size_t)degree);
    for (int i = 0; i < len; i++)
    {
        uint8_t f = data[i] ^ res[0];
        memmove(res, res + 1, (size_t)(degree - 1));
        res[degree - 1] = 0;
        for (int j = 0; j < degree; j++)
            res[j] ^= gf_mul(div[j], f);
    }
}

// ---- Drawing --------------------------------------------------------------

static void set_fn(dm_qr *q, int x, int y, bool dark)
{
    q->m[y * q->size + x] = (uint8_t)(2 | (dark ? 1 : 0));
}

static int imax(int a, int b)
{
    return a > b ? a : b;
}

static void draw_finder(dm_qr *q, int cx, int cy)
{
    for (int dy = -4; dy <= 4; dy++)
        for (int dx = -4; dx <= 4; dx++)
        {
            int x = cx + dx, y = cy + dy;
            if (x < 0 || y < 0 || x >= q->size || y >= q->size)
                continue;
            int d = imax(abs(dx), abs(dy));
            set_fn(q, x, y, d != 2 && d != 4);
        }
}

static void draw_align(dm_qr *q, int cx, int cy)
{
    for (int dy = -2; dy <= 2; dy++)
        for (int dx = -2; dx <= 2; dx++)
            set_fn(q, cx + dx, cy + dy, imax(abs(dx), abs(dy)) != 1);
}

static int align_pos(int ver, int *pos)
{
    if (ver == 1)
        return 0;
    int n = ver / 7 + 2;
    int step = (ver * 8 + n * 3 + 5) / (n * 4 - 4) * 2;
    pos[0] = 6;
    for (int i = n - 1, p = 17 + 4 * ver - 7; i >= 1; i--, p -= step)
        pos[i] = p;
    return n;
}

static void draw_format(dm_qr *q, int mask)
{
    // Level bits: L is 01, M is 00.
    int data = (q->ecc == DM_QR_ECC_L ? 1 : 0) << 3 | mask;
    int rem = data;
    for (int i = 0; i < 10; i++)
        rem = (rem << 1) ^ ((rem >> 9) * 0x537);
    int bits = ((data << 10) | rem) ^ 0x5412;
    int s = q->size;

    for (int i = 0; i <= 5; i++)
        set_fn(q, 8, i, (bits >> i) & 1);
    set_fn(q, 8, 7, (bits >> 6) & 1);
    set_fn(q, 8, 8, (bits >> 7) & 1);
    set_fn(q, 7, 8, (bits >> 8) & 1);
    for (int i = 9; i < 15; i++)
        set_fn(q, 14 - i, 8, (bits >> i) & 1);

    for (int i = 0; i < 8; i++)
        set_fn(q, s - 1 - i, 8, (bits >> i) & 1);
    for (int i = 8; i < 15; i++)
        set_fn(q, 8, s - 15 + i, (bits >> i) & 1);
    set_fn(q, 8, s - 8, true); // the dark module
}

static void draw_version(dm_qr *q)
{
    if (q->version < 7)
        return;
    int rem = q->version;
    for (int i = 0; i < 12; i++)
        rem = (rem << 1) ^ ((rem >> 11) * 0x1F25);
    long bits = (long)q->version << 12 | rem;
    for (int i = 0; i < 18; i++)
    {
        bool bit = (bits >> i) & 1;
        int a = q->size - 11 + i % 3, b = i / 3;
        set_fn(q, a, b, bit);
        set_fn(q, b, a, bit);
    }
}

static void draw_function(dm_qr *q)
{
    int s = q->size;
    for (int i = 0; i < s; i++)
    {
        set_fn(q, 6, i, i % 2 == 0);
        set_fn(q, i, 6, i % 2 == 0);
    }
    draw_finder(q, 3, 3);
    draw_finder(q, s - 4, 3);
    draw_finder(q, 3, s - 4);

    int pos[7];
    int n = align_pos(q->version, pos);
    for (int i = 0; i < n; i++)
        for (int j = 0; j < n; j++)
        {
            if ((i == 0 && j == 0) || (i == 0 && j == n - 1) || (i == n - 1 && j == 0))
                continue; // these overlap the finders
            draw_align(q, pos[i], pos[j]);
        }

    draw_format(q, 0); // reserves the area; the real bits follow the mask
    draw_version(q);
}

static void draw_codewords(dm_qr *q, const uint8_t *cw, int n)
{
    int s = q->size, i = 0;
    for (int right = s - 1; right >= 1; right -= 2)
    {
        if (right == 6)
            right = 5; // the vertical timing pattern takes column 6
        for (int vert = 0; vert < s; vert++)
            for (int j = 0; j < 2; j++)
            {
                int x = right - j;
                bool up = ((right + 1) & 2) == 0;
                int y = up ? s - 1 - vert : vert;
                uint8_t *c = &q->m[y * s + x];
                if (!(*c & 2) && i < n * 8)
                {
                    if ((cw[i >> 3] >> (7 - (i & 7))) & 1)
                        *c |= 1;
                    i++;
                }
            }
    }
}

static bool mask_bit(int mask, int x, int y)
{
    switch (mask)
    {
    case 0:
        return (x + y) % 2 == 0;
    case 1:
        return y % 2 == 0;
    case 2:
        return x % 3 == 0;
    case 3:
        return (x + y) % 3 == 0;
    case 4:
        return (x / 3 + y / 2) % 2 == 0;
    case 5:
        return x * y % 2 + x * y % 3 == 0;
    case 6:
        return (x * y % 2 + x * y % 3) % 2 == 0;
    default:
        return ((x + y) % 2 + x * y % 3) % 2 == 0;
    }
}

static void apply_mask(dm_qr *q, int mask)
{
    for (int y = 0; y < q->size; y++)
        for (int x = 0; x < q->size; x++)
        {
            uint8_t *c = &q->m[y * q->size + x];
            if (!(*c & 2) && mask_bit(mask, x, y))
                *c ^= 1;
        }
}

// ---- Mask penalty ---------------------------------------------------------

static void hist_add(int *h, int run, int size)
{
    if (h[0] == 0)
        run += size; // light border before the first run
    memmove(h + 1, h, 6 * sizeof(int));
    h[0] = run;
}

static int hist_count(const int *h)
{
    int n = h[1];
    bool core = n > 0 && h[2] == n && h[3] == n * 3 && h[4] == n && h[5] == n;
    return (core && h[0] >= n * 4 && h[6] >= n ? 1 : 0) + (core && h[6] >= n * 4 && h[0] >= n ? 1 : 0);
}

static int hist_end(int *h, bool color, int run, int size)
{
    if (color)
    {
        hist_add(h, run, size);
        run = 0;
    }
    run += size; // light border after the last run
    hist_add(h, run, size);
    return hist_count(h);
}

static long penalty(const dm_qr *q)
{
    int s = q->size;
    long r = 0;
    for (int pass = 0; pass < 2; pass++)
        for (int a = 0; a < s; a++)
        {
            bool color = false;
            int run = 0;
            int h[7] = { 0 };
            for (int b = 0; b < s; b++)
            {
                bool d = pass == 0 ? dm_qr_dark(q, b, a) : dm_qr_dark(q, a, b);
                if (d == color)
                {
                    run++;
                    if (run == 5)
                        r += 3;
                    else if (run > 5)
                        r++;
                }
                else
                {
                    hist_add(h, run, s);
                    if (!color)
                        r += hist_count(h) * 40;
                    color = d;
                    run = 1;
                }
            }
            r += hist_end(h, color, run, s) * 40;
        }

    for (int y = 0; y < s - 1; y++)
        for (int x = 0; x < s - 1; x++)
        {
            bool c = dm_qr_dark(q, x, y);
            if (c == dm_qr_dark(q, x + 1, y) && c == dm_qr_dark(q, x, y + 1) && c == dm_qr_dark(q, x + 1, y + 1))
                r += 3;
        }

    int dark = 0, total = s * s;
    for (int i = 0; i < total; i++)
        dark += q->m[i] & 1;
    int k = (abs(dark * 20 - total * 10) + total - 1) / total - 1;
    return r + k * 10;
}

// ---- Encoder --------------------------------------------------------------

static void put_bits(uint8_t *buf, int *nbits, unsigned long val, int n)
{
    for (int b = n - 1; b >= 0; b--, (*nbits)++)
        if ((val >> b) & 1)
            buf[*nbits >> 3] |= (uint8_t)(0x80 >> (*nbits & 7));
}

bool dm_qr_encode(const uint8_t *data, size_t len, int ecc, int max_version, dm_qr *q)
{
    static uint8_t dat[MAX_RAW], cw[MAX_RAW], eccb[MAX_BLOCKS][MAX_ECC];

    if (!q || (len && !data) || (ecc != DM_QR_ECC_L && ecc != DM_QR_ECC_M))
        return false;
    if (max_version > DM_QR_MAX_VERSION)
        max_version = DM_QR_MAX_VERSION;
    int ver = 1;
    while (ver <= max_version && (long)len > dm_qr_capacity(ver, ecc))
        ver++;
    if (ver > max_version)
        return false;

    // Byte mode segment, terminator and pad bytes.
    int ndata = data_codewords(ver, ecc);
    memset(dat, 0, sizeof(dat));
    int nbits = 0;
    put_bits(dat, &nbits, 4, 4);
    put_bits(dat, &nbits, len, ver < 10 ? 8 : 16);
    for (size_t i = 0; i < len; i++)
        put_bits(dat, &nbits, data[i], 8);
    nbits += 4; // terminator, as far as it fits
    if (nbits > ndata * 8)
        nbits = ndata * 8;
    int nbytes = (nbits + 7) / 8;
    for (int i = nbytes, pad = 0xEC; i < ndata; i++, pad ^= 0xEC ^ 0x11)
        dat[i] = (uint8_t)pad;

    // Error correction per block, then interleave.
    int nblocks = k_blocks[ecc][ver], ecclen = k_ecc_len[ecc][ver];
    int raw = raw_modules(ver) / 8;
    int nshort = nblocks - raw % nblocks;
    int shortdata = raw / nblocks - ecclen;
    uint8_t div[MAX_ECC];
    rs_divisor(ecclen, div);
    int off[MAX_BLOCKS];
    for (int b = 0, o = 0; b < nblocks; b++)
    {
        int dl = shortdata + (b < nshort ? 0 : 1);
        off[b] = o;
        rs_remainder(dat + o, dl, div, ecclen, eccb[b]);
        o += dl;
    }
    int n = 0;
    for (int i = 0; i <= shortdata; i++)
        for (int b = 0; b < nblocks; b++)
            if (i < shortdata || b >= nshort)
                cw[n++] = dat[off[b] + i];
    for (int i = 0; i < ecclen; i++)
        for (int b = 0; b < nblocks; b++)
            cw[n++] = eccb[b][i];

    q->version = ver;
    q->size = 17 + 4 * ver;
    q->ecc = ecc;
    memset(q->m, 0, sizeof(q->m));
    draw_function(q);
    draw_codewords(q, cw, n);

    long best = -1;
    int best_mask = 0;
    for (int mask = 0; mask < 8; mask++)
    {
        apply_mask(q, mask);
        draw_format(q, mask);
        long p = penalty(q);
        if (best < 0 || p < best)
        {
            best = p;
            best_mask = mask;
        }
        apply_mask(q, mask); // undo
    }
    apply_mask(q, best_mask);
    draw_format(q, best_mask);
    q->mask = best_mask;
    return true;
}
