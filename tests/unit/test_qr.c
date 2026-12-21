// DS Medic - QR encoder tests: a small independent reader checks the
// patterns, reads the bits back, verifies every Reed-Solomon block and
// compares the decoded bytes.
// SPDX-License-Identifier: MIT
#include "tt.h"

#include <stdlib.h>

#include "qr.h"

// Alignment pattern centres from ISO/IEC 18004 annex E.
static const uint8_t k_align[16][5] = {
    { 0 },          { 0 },          { 6, 18 },      { 6, 22 },      { 6, 26 },      { 6, 30 },
    { 6, 34 },      { 6, 22, 38 },  { 6, 24, 42 },  { 6, 26, 46 },  { 6, 28, 50 },  { 6, 30, 54 },
    { 6, 32, 58 },  { 6, 34, 62 },  { 6, 26, 46, 66 }, { 6, 26, 48, 70 },
};
static int align_count(int v)
{
    return v == 1 ? 0 : v < 7 ? 2 : v < 14 ? 3 : 4;
}
// Data codewords, blocks and ECC per block (table 9), L and M.
static const struct
{
    int total, blocks, ecc;
} k_layout[2][16] = {
    { { 0, 0, 0 },     { 26, 1, 7 },    { 44, 1, 10 },   { 70, 1, 15 },   { 100, 1, 20 },  { 134, 1, 26 },
      { 172, 2, 18 },  { 196, 2, 20 },  { 242, 2, 24 },  { 292, 2, 30 },  { 346, 4, 18 },  { 404, 4, 20 },
      { 466, 4, 24 },  { 532, 4, 26 },  { 581, 4, 30 },  { 655, 6, 22 } },
    { { 0, 0, 0 },     { 26, 1, 10 },   { 44, 1, 16 },   { 70, 1, 26 },   { 100, 2, 18 },  { 134, 2, 24 },
      { 172, 4, 16 },  { 196, 4, 18 },  { 242, 4, 22 },  { 292, 5, 22 },  { 346, 5, 26 },  { 404, 5, 30 },
      { 466, 8, 22 },  { 532, 9, 22 },  { 581, 9, 24 },  { 655, 10, 24 } },
};

static uint8_t g_exp[512], g_log[256];
static void gf_init(void)
{
    int x = 1;
    for (int i = 0; i < 255; i++)
    {
        g_exp[i] = (uint8_t)x;
        g_log[x] = (uint8_t)i;
        x <<= 1;
        if (x & 0x100)
            x ^= 0x11D;
    }
    for (int i = 255; i < 512; i++)
        g_exp[i] = g_exp[i - 255];
}

// Function module map built from the spec, not from the encoder's marks.
static bool is_function(int v, int x, int y)
{
    int s = 17 + 4 * v;
    if ((x < 9 && y < 9) || (x >= s - 8 && y < 9) || (x < 9 && y >= s - 8))
        return true; // finders, separators, format areas
    if (x == 6 || y == 6)
        return true;
    int n = align_count(v);
    for (int i = 0; i < n; i++)
        for (int j = 0; j < n; j++)
        {
            if ((i == 0 && j == 0) || (i == 0 && j == n - 1) || (i == n - 1 && j == 0))
                continue;
            int cx = k_align[v][i], cy = k_align[v][j];
            if (x >= cx - 2 && x <= cx + 2 && y >= cy - 2 && y <= cy + 2)
                return true;
        }
    if (v >= 7 && ((x >= s - 11 && x < s - 8 && y < 6) || (y >= s - 11 && y < s - 8 && x < 6)))
        return true;
    return false;
}

static bool mask_at(int m, int x, int y)
{
    int i = y, j = x; // the spec writes (i, j) = (row, column)
    switch (m)
    {
    case 0: return (i + j) % 2 == 0;
    case 1: return i % 2 == 0;
    case 2: return j % 3 == 0;
    case 3: return (i + j) % 3 == 0;
    case 4: return (i / 2 + j / 3) % 2 == 0;
    case 5: return (i * j) % 2 + (i * j) % 3 == 0;
    case 6: return ((i * j) % 2 + (i * j) % 3) % 2 == 0;
    default: return ((i * j) % 3 + (i + j) % 2) % 2 == 0;
    }
}

static int get_bits(const uint8_t *dat, int *bp, int n)
{
    int v = 0;
    for (int k = 0; k < n; k++, (*bp)++)
        v = (v << 1) | ((dat[*bp >> 3] >> (7 - (*bp & 7))) & 1);
    return v;
}

// Reads the symbol back. Returns the decoded length, or -1 on any error.
static int qr_read(const dm_qr *q, uint8_t *out, int outcap, int *ecc_out)
{
    static uint8_t cw[700], dat[700];
    int v = q->version, s = q->size;
    if (v < 1 || v > 15 || s != 17 + 4 * v)
        return -1;

    // Finder patterns, with their light separators.
    const int fx[3] = { 3, s - 4, 3 }, fy[3] = { 3, 3, s - 4 };
    for (int f = 0; f < 3; f++)
        for (int dy = -4; dy <= 4; dy++)
            for (int dx = -4; dx <= 4; dx++)
            {
                int x = fx[f] + dx, y = fy[f] + dy;
                if (x < 0 || y < 0 || x >= s || y >= s)
                    continue;
                int d = abs(dx) > abs(dy) ? abs(dx) : abs(dy);
                if (dm_qr_dark(q, x, y) != (d != 2 && d != 4))
                    return -1;
            }
    for (int i = 8; i < s - 8; i++)
        if (dm_qr_dark(q, i, 6) != (i % 2 == 0) || dm_qr_dark(q, 6, i) != (i % 2 == 0))
            return -1;
    int n = align_count(v);
    for (int i = 0; i < n; i++)
        for (int j = 0; j < n; j++)
        {
            if ((i == 0 && j == 0) || (i == 0 && j == n - 1) || (i == n - 1 && j == 0))
                continue;
            for (int dy = -2; dy <= 2; dy++)
                for (int dx = -2; dx <= 2; dx++)
                {
                    int d = abs(dx) > abs(dy) ? abs(dx) : abs(dy);
                    if (dm_qr_dark(q, k_align[v][i] + dx, k_align[v][j] + dy) != (d != 1))
                        return -1;
                }
        }
    if (!dm_qr_dark(q, 8, s - 8))
        return -1;

    // Format information, both copies, BCH checked.
    int f1 = 0, f2 = 0;
    for (int i = 0; i <= 5; i++)
        f1 |= dm_qr_dark(q, 8, i) << i;
    f1 |= dm_qr_dark(q, 8, 7) << 6;
    f1 |= dm_qr_dark(q, 8, 8) << 7;
    f1 |= dm_qr_dark(q, 7, 8) << 8;
    for (int i = 9; i < 15; i++)
        f1 |= dm_qr_dark(q, 14 - i, 8) << i;
    for (int i = 0; i < 8; i++)
        f2 |= dm_qr_dark(q, s - 1 - i, 8) << i;
    for (int i = 8; i < 15; i++)
        f2 |= dm_qr_dark(q, 8, s - 15 + i) << i;
    if (f1 != f2)
        return -1;
    int fmt = f1 ^ 0x5412;
    int rem = fmt >> 10;
    for (int i = 0; i < 10; i++)
        rem = (rem << 1) ^ ((rem >> 9) * 0x537);
    if ((rem & 0x3FF) != (fmt & 0x3FF))
        return -1;
    int level = fmt >> 13, mask = (fmt >> 10) & 7;
    int ecc = level == 1 ? 0 : level == 0 ? 1 : -1; // L = 01, M = 00
    if (ecc < 0)
        return -1;
    *ecc_out = ecc;

    // Version information.
    if (v >= 7)
    {
        long bits = 0;
        for (int i = 0; i < 18; i++)
        {
            int a = s - 11 + i % 3, b = i / 3;
            if (dm_qr_dark(q, a, b) != dm_qr_dark(q, b, a))
                return -1;
            bits |= (long)dm_qr_dark(q, a, b) << i;
        }
        if ((bits >> 12) != v)
            return -1;
    }

    // Bits in zigzag order, unmasked.
    int total = k_layout[ecc][v].total, nbits = 0;
    memset(cw, 0, sizeof(cw));
    for (int right = s - 1; right >= 1; right -= 2)
    {
        if (right == 6)
            right = 5;
        bool up = ((s - 1 - right) / 2) % 2 == 0; // pairs alternate, starting upwards
        for (int k = 0; k < s; k++)
            for (int c = 0; c < 2; c++)
            {
                int x = right - c, y = up ? s - 1 - k : k;
                if (is_function(v, x, y))
                    continue;
                bool bit = dm_qr_dark(q, x, y) ^ mask_at(mask, x, y);
                if (nbits < total * 8 && bit)
                    cw[nbits >> 3] |= (uint8_t)(0x80 >> (nbits & 7));
                nbits++;
            }
    }
    if (nbits < total * 8)
        return -1;

    // De-interleave and check every block's syndromes.
    int nb = k_layout[ecc][v].blocks, el = k_layout[ecc][v].ecc;
    int nlong = total % nb, shortlen = total / nb, sd = shortlen - el;
    int ndata = total - nb * el;
    static uint8_t blk[16][160];
    int pos = 0;
    for (int i = 0; i < sd + 1; i++)
        for (int b = 0; b < nb; b++)
            if (i < sd || b >= nb - nlong)
                blk[b][i] = cw[pos++];
    for (int i = 0; i < el; i++)
        for (int b = 0; b < nb; b++)
            blk[b][sd + (b >= nb - nlong ? 1 : 0) + i] = cw[pos++];
    if (pos != total)
        return -1;
    int dp = 0;
    for (int b = 0; b < nb; b++)
    {
        int len = shortlen + (b >= nb - nlong ? 1 : 0);
        for (int r = 0; r < el; r++)
        {
            int syn = 0;
            for (int j = 0; j < len; j++)
            {
                syn = syn ? g_exp[g_log[syn] + r] : 0; // syn * alpha^r
                syn ^= blk[b][j];
            }
            if (syn)
                return -1;
        }
        memcpy(dat + dp, blk[b], (size_t)(len - el));
        dp += len - el;
    }
    if (dp != ndata)
        return -1;

    // Byte mode segment, then terminator and pad bytes.
    int bp = 0;
    if (get_bits(dat, &bp, 4) != 4)
        return -1;
    int len = get_bits(dat, &bp, v < 10 ? 8 : 16);
    if (len > outcap || bp + len * 8 > ndata * 8)
        return -1;
    for (int i = 0; i < len; i++)
        out[i] = (uint8_t)get_bits(dat, &bp, 8);
    int term = ndata * 8 - bp < 4 ? ndata * 8 - bp : 4;
    if (term && get_bits(dat, &bp, term) != 0)
        return -1;
    while (bp & 7)
        if (get_bits(dat, &bp, 1) != 0)
            return -1;
    for (int pad = 0xEC; bp < ndata * 8; pad ^= 0xEC ^ 0x11)
        if (get_bits(dat, &bp, 8) != pad)
            return -1;
    return len;
}

static void check_roundtrip(const char *what, const uint8_t *data, int len, int ecc, int want_version)
{
    static dm_qr q;
    static uint8_t back[600];
    tt_current = what;
    CHECK(dm_qr_encode(data, (size_t)len, ecc, DM_QR_MAX_VERSION, &q));
    if (want_version)
        CHECK_EQ(q.version, want_version);
    int got_ecc = -1;
    int n = qr_read(&q, back, (int)sizeof(back), &got_ecc);
    CHECK_EQ(n, len);
    CHECK_EQ(got_ecc, ecc);
    CHECK(n == len && memcmp(back, data, (size_t)len) == 0);
    // Function modules are marked, and the marks match the spec's map.
    int wrong = 0;
    for (int y = 0; y < q.size; y++)
        for (int x = 0; x < q.size; x++)
            if (((q.m[y * q.size + x] & 2) != 0) != is_function(q.version, x, y))
                wrong++;
    CHECK_EQ(wrong, 0);
}

static void test_qr_capacity(void)
{
    // Byte mode capacities from ISO/IEC 18004 table 7.
    CHECK_EQ(dm_qr_capacity(1, DM_QR_ECC_L), 17);
    CHECK_EQ(dm_qr_capacity(1, DM_QR_ECC_M), 14);
    CHECK_EQ(dm_qr_capacity(2, DM_QR_ECC_L), 32);
    CHECK_EQ(dm_qr_capacity(5, DM_QR_ECC_M), 84);
    CHECK_EQ(dm_qr_capacity(7, DM_QR_ECC_L), 154);
    CHECK_EQ(dm_qr_capacity(9, DM_QR_ECC_L), 230);
    CHECK_EQ(dm_qr_capacity(10, DM_QR_ECC_L), 271);
    CHECK_EQ(dm_qr_capacity(10, DM_QR_ECC_M), 213);
    CHECK_EQ(dm_qr_capacity(14, DM_QR_ECC_M), 362);
    CHECK_EQ(dm_qr_capacity(15, DM_QR_ECC_L), 520);
    CHECK_EQ(dm_qr_capacity(15, DM_QR_ECC_M), 412);
    CHECK_EQ(dm_qr_capacity(16, DM_QR_ECC_L), 0);
    CHECK_EQ(dm_qr_capacity(0, DM_QR_ECC_L), 0);
    CHECK_EQ(dm_qr_capacity(3, 2), 0);
}

static void test_qr_roundtrip(void)
{
    gf_init();
    static uint8_t buf[600];
    const char *hello = "DS Medic 1.2.0";
    check_roundtrip("qr 1-L", (const uint8_t *)hello, (int)strlen(hello), DM_QR_ECC_L, 1);
    check_roundtrip("qr empty", (const uint8_t *)"", 0, DM_QR_ECC_M, 1);
    // Every version and both levels, filled to capacity and to one byte
    // past the previous version, with every byte value.
    for (int v = 1; v <= DM_QR_MAX_VERSION; v++)
        for (int e = 0; e < 2; e++)
        {
            int cap = dm_qr_capacity(v, e);
            for (int i = 0; i < cap; i++)
                buf[i] = (uint8_t)(i * 37 + v * 11 + e);
            check_roundtrip("qr full", buf, cap, e, v);
            int prev = v > 1 ? dm_qr_capacity(v - 1, e) + 1 : 1;
            check_roundtrip("qr just over", buf, prev, e, v);
        }
    tt_current = "qr limits";
    static dm_qr q;
    CHECK(!dm_qr_encode(buf, 521, DM_QR_ECC_L, DM_QR_MAX_VERSION, &q));
    CHECK(!dm_qr_encode(buf, 100, DM_QR_ECC_L, 4, &q));
    CHECK(dm_qr_encode(buf, 100, DM_QR_ECC_L, 5, &q));
    CHECK_EQ(q.version, 5);
    CHECK(!dm_qr_encode(buf, 10, 7, 15, &q));
    CHECK(!dm_qr_encode(NULL, 10, DM_QR_ECC_L, 15, &q));
}

const tt_case qr_tests[] = {
    TT_CASE(test_qr_capacity),
    TT_CASE(test_qr_roundtrip),
    { NULL, NULL },
};
