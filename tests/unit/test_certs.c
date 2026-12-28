// DS Medic - the DSi's certificate file, with made-up signatures and keys.
// SPDX-License-Identifier: MIT
#include <stdlib.h>
#include <string.h>

#include "dsi_certs.h"
#include "tt.h"

typedef struct
{
    uint8_t *data;
    uint32_t size;
} file;

static void put(file *f, const void *p, uint32_t n)
{
    f->data = realloc(f->data, f->size + n);
    if (p)
        memcpy(f->data + f->size, p, n);
    else
        memset(f->data + f->size, 0, n);
    f->size += n;
}

static void put_type(file *f, uint32_t type)
{
    const uint8_t b[4] = { (uint8_t)(type >> 24), (uint8_t)(type >> 16), (uint8_t)(type >> 8), (uint8_t)type };
    put(f, b, 4);
}

static void put_name(file *f, const char *name)
{
    char b[0x40] = { 0 };
    memcpy(b, name, strlen(name));
    put(f, b, sizeof(b));
}

static void put_noise(file *f, uint32_t n)
{
    static uint32_t x = 12345;
    for (; n; n--)
    {
        x = x * 1103515245 + 12345;
        const uint8_t b = (uint8_t)(x >> 16);
        put(f, &b, 1);
    }
}

// A certificate as GBATEK describes it. CA is the only one with a long signature, MS the only one with a short key.
static void put_cert(file *f, const char *name)
{
    const bool ca = !strncmp(name, "CA", 2), ecc = !strncmp(name, "MS", 2);
    put_type(f, ca ? 0x00010000 : 0x00010001);
    put_noise(f, ca ? 0x200 : 0x100);
    put(f, NULL, 0x3C);
    put_name(f, ca ? "Root" : "Root-CA00000001");
    put_type(f, ecc ? 2 : 1);
    put_name(f, name);
    put_noise(f, 4 + (ecc ? 0x3C : 0x100));
    if (!ecc)
        put_type(f, 0x00010001);
    put(f, NULL, ecc ? 0x3C : 0x34);
}

// names: "XS00000006 CA00000001 ..."
static file make(const char *names)
{
    file f = { NULL, 0 };
    char one[11] = { 0 };
    for (; *names; names += names[10] ? 11 : 10)
    {
        memcpy(one, names, 10);
        put_cert(&f, one);
    }
    return f;
}

#define THREE "XS00000006 CA00000001 CP00000007"

static void test_certs_order(void)
{
    static const struct
    {
        const char *names;
        uint32_t size;
        int count;
        bool menu, all;
    } k[] = {
        { THREE, 0xA00, 3, true, true },                       // a new DSi
        { THREE " MS00000008 XS00000003", 0xF40, 5, true, true }, // after the DSi Shop, says GBATEK
        { THREE " XS00000003 MS00000008", 0xF40, 5, true, true },
        { THREE " MS00000008", 0xC40, 4, true, true },
        { THREE " XS00000003", 0xD00, 4, true, true },
        { "CP00000007 CA00000001 XS00000006", 0xA00, 3, true, true },
        { THREE " MS00000008 XS00000003 XS00000003", 0x1240, 6, true, true },
        { "CA00000001 CP00000007", 0x700, 2, true, false }, // the menu starts, but every DSi has the third one
        { "XS00000006 CA00000001", 0x700, 2, false, false },
        { "XS00000006 CP00000007", 0x600, 2, false, false },
        { "", 0, 0, false, false },
    };
    for (size_t i = 0; i < DM_ARRAY_LEN(k); i++)
    {
        file f = make(k[i].names);
        dm_certs c;
        dm_certs_read(f.data, f.size, &c);
        CHECK_EQ(f.size, k[i].size);
        CHECK_EQ(c.count, k[i].count);
        CHECK_EQ(c.menu, k[i].menu);
        CHECK_EQ(c.all, k[i].all);
        if (c.count)
            CHECK(!strncmp(c.name[c.count - 1], k[i].names + 11 * (c.count - 1), 10));
        free(f.data);
    }
}

// Wherever a sector is lost, it is noticed; and when it is in one of the two that the menu needs, that is known too.
static void test_certs_lost_sector(void)
{
    static const char *const k_names[] = { THREE, THREE " MS00000008 XS00000003", THREE " XS00000003",
                                           "CP00000007 XS00000006 CA00000001" };
    static const uint32_t k_needed[][2] = { { 0x300, 0xA00 }, { 0x300, 0xA00 }, { 0x300, 0xA00 }, { 0, 0xA00 } };
    for (size_t i = 0; i < DM_ARRAY_LEN(k_names); i++)
        for (int kind = 0; kind < 3; kind++)
        {
            file f = make(k_names[i]);
            uint8_t keep[512];
            for (uint32_t at = 0; at < f.size; at += 512)
            {
                const uint32_t n = DM_MIN(f.size - at, 512u);
                memcpy(keep, f.data + at, n);
                for (uint32_t b = 0; b < n; b++)
                    f.data[at + b] = kind == 0 ? 0 : kind == 1 ? 0xFF : (uint8_t)(b * 73 + 41);
                dm_certs c;
                dm_certs_read(f.data, f.size, &c);
                CHECK(!c.all);
                if (at + n > k_needed[i][0] && at < k_needed[i][1])
                    CHECK(!c.menu);
                memcpy(f.data + at, keep, n);
            }
            dm_certs c;
            dm_certs_read(f.data, f.size, &c);
            CHECK(c.all);
            free(f.data);
        }
}

// Anything behind them, and a file that is cut off.
static void test_certs_ends(void)
{
    dm_certs c;
    file f = make(THREE);
    for (uint32_t n = 0; n < f.size; n += 7)
    {
        uint8_t *cut = malloc(n ? n : 1); // of just this size: the address checker sees a read behind it
        memcpy(cut, f.data, n);
        dm_certs_read(cut, n, &c);
        CHECK(!c.menu && !c.all && c.count < 3);
        free(cut);
    }
    put_noise(&f, 64);
    dm_certs_read(f.data, f.size, &c);
    CHECK(c.menu && !c.all);
    CHECK_EQ(c.count, 3);
    free(f.data);
}

const tt_case certs_tests[] = {
    TT_CASE(test_certs_order),
    TT_CASE(test_certs_lost_sector),
    TT_CASE(test_certs_ends),
    { NULL, NULL },
};
