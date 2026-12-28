// DS Medic - unit tests: Health History's file, and File Check.
// SPDX-License-Identifier: MIT
#include <stdlib.h>

#include "filecheck.h"
#include "history.h"
#include "tt.h"

static dm_hist_entry entry(const char *when, const char *check)
{
    dm_hist_entry e;
    memset(&e, 0, sizeof(e));
    dm_strlcpy(e.when, when, sizeof(e.when));
    dm_strlcpy(e.check, check, sizeof(e.check));
    e.bad_blocks = -1;
    return e;
}

static void add(dm_hist_entry *e, const char *id, dm_status st)
{
    dm_strlcpy(e->part[e->n].id, id, sizeof(e->part[0].id));
    e->part[e->n++].status = (uint8_t)st;
}

static void test_history_file(void)
{
    static char text[8000];
    char line[400];
    dm_hist_entry a = entry("2026-12-23 14:05", "Quick"), got[5];
    add(&a, "firmware", ST_PASS);
    add(&a, "power", ST_WARN);
    add(&a, "nand", ST_FAIL);
    add(&a, "sysinfo", ST_INFO);
    size_t n = dm_hist_line(&a, line, sizeof(line));
    CHECK_EQ(n, strlen(line));
    CHECK_STR(line, "2026-12-23 14:05,Quick,firmware=PASS power=WARN nand=FAIL sysinfo=INFO\r\n");
    CHECK_EQ(dm_hist_line(&a, line, n), 0); // one byte too small
    dm_hist_line(&a, line, sizeof(line));

    snprintf(text, sizeof(text), "%s%s", DM_HIST_HEAD, line);
    CHECK_EQ(dm_hist_parse(text, strlen(text), got, 5), 1); // the first line is no entry
    CHECK_STR(got[0].when, "2026-12-23 14:05");
    CHECK_STR(got[0].check, "Quick");
    CHECK_EQ(got[0].n, 4);
    CHECK_EQ(dm_hist_part(&got[0], "firmware"), ST_PASS);
    CHECK_EQ(dm_hist_part(&got[0], "nand"), ST_FAIL);
    CHECK_EQ(dm_hist_part(&got[0], "wifi"), ST_NONE);
    dm_counts c = dm_hist_counts(&got[0]);
    CHECK(c.good == 2 && c.look == 1 && c.bad == 1);

    // a clock that is not set
    dm_hist_entry b = entry("(clock not set)", "Full");
    add(&b, "clock", ST_WARN);
    CHECK(dm_hist_line(&b, line, sizeof(line)) > 0);
    CHECK_STR(line, "(clock not set),Full,clock=WARN\r\n");
    CHECK_EQ(dm_hist_parse(line, strlen(line), got, 5), 1);
    CHECK_STR(got[0].when, "(clock not set)");

    // the number of bad blocks comes last
    CHECK_EQ(got[0].bad_blocks, -1);
    b.bad_blocks = 12;
    n = dm_hist_line(&b, line, sizeof(line));
    CHECK_STR(line, "(clock not set),Full,clock=WARN badblocks=12\r\n");
    CHECK_EQ(n, strlen(line));
    CHECK_EQ(dm_hist_line(&b, line, n), 0);
    static const struct
    {
        const char *text;
        int bad;
    } k_counts[] = { { "a,Quick,nand=PASS badblocks=0", 0 },   { "a,Quick,nand=PASS badblocks=1920\r\n", 1920 },
                     { "a,Quick,nand=PASS badblocks=", -1 },   { "a,Quick,nand=PASS badblocks=x", -1 },
                     { "a,Quick,nand=PASS badblocks=-3", -1 }, { "a,Quick,nand=PASS badblocks=99999999999999", -1 },
                     { "a,Quick,nand=PASS badblocks=2x", -1 } };
    for (unsigned i = 0; i < DM_ARRAY_LEN(k_counts); i++)
    {
        CHECK_EQ(dm_hist_parse(k_counts[i].text, strlen(k_counts[i].text), got, 5), 1);
        CHECK_EQ(got[0].bad_blocks, k_counts[i].bad);
        CHECK_EQ(got[0].n, 1);
    }

    // the newest ones are kept, oldest first
    size_t w = 0;
    for (int i = 0; i < 9; i++)
        w += (size_t)snprintf(text + w, sizeof(text) - w, "2026-12-%02d 10:00,Quick,power=PASS\n", i + 1);
    CHECK_EQ(dm_hist_parse(text, w, got, 5), 5);
    CHECK_STR(got[0].when, "2026-12-05 10:00");
    CHECK_STR(got[4].when, "2026-12-09 10:00");

    // lines that DS Medic did not write, and those of test versions that still had scores
    static const char *const k_bad[] = { "", ",", ",,,", "x", "a,b", "a,b,", "a,b,c", "a,b,c=", "a,b,c=d", "a,b,=PASS",
                                         "a,,c=PASS", ",b,c=PASS", "2026-12-23 14:05 and more,Quick,c=PASS",
                                         "a,a check with a long name,c=PASS", "a\tb,c,d=PASS", "a,Quick,87,power=100" };
    for (unsigned i = 0; i < DM_ARRAY_LEN(k_bad); i++)
        CHECK_EQ(dm_hist_parse(k_bad[i], strlen(k_bad[i]), got, 5), 0);
    // a part that cannot be read ends the line, those before it stay
    static const char odd[] = "a,Quick,power=PASS wifi=GOOD clock=FAIL\na,Quick,power=WARN nand";
    CHECK_EQ(dm_hist_parse(odd, sizeof(odd) - 1, got, 5), 2);
    CHECK_EQ(got[0].n, 1);
    CHECK_EQ(got[1].n, 1);
    CHECK_EQ(dm_hist_part(&got[1], "power"), ST_WARN);
    // more parts than fit
    w = (size_t)snprintf(text, sizeof(text), "a,Quick,");
    for (int i = 0; i < DM_HIST_PARTS + 5; i++)
        w += (size_t)snprintf(text + w, sizeof(text) - w, "p%d=PASS ", i);
    CHECK_EQ(dm_hist_parse(text, w, got, 5), 1);
    CHECK_EQ(got[0].n, DM_HIST_PARTS);
}

static void hex_of(const uint8_t *d, size_t n, char *out)
{
    for (size_t i = 0; i < n; i++)
        snprintf(out + 2 * i, 3, "%02x", d[i]);
}

static void test_sha256(void)
{
    // the examples of FIPS 180-4, and lengths around a block
    static const struct
    {
        const char *text, *sum;
    } k[] = {
        { "", "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855" },
        { "abc", "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad" },
        { "abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq",
          "248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1" },
    };
    uint8_t out[32];
    char h[65];
    dm_sha256_ctx c;
    for (unsigned i = 0; i < DM_ARRAY_LEN(k); i++)
    {
        dm_sha256_init(&c);
        dm_sha256_update(&c, k[i].text, strlen(k[i].text));
        dm_sha256_final(&c, out);
        hex_of(out, 32, h);
        CHECK_STR(h, k[i].sum);
    }
    static uint8_t a[1000];
    memset(a, 'a', sizeof(a));
    dm_sha256_init(&c);
    for (int i = 0; i < 1000; i++)
        dm_sha256_update(&c, a, sizeof(a));
    dm_sha256_final(&c, out);
    hex_of(out, 32, h);
    CHECK_STR(h, "cdc76e5c9914fb9281a1c7e284d73e67f1809a48a497200e046d39ccc7112cd0"); // a million times "a"
    // in one piece or in many: the same
    for (size_t n = 54; n < 131; n++)
    {
        uint8_t two[32];
        dm_sha256_init(&c);
        dm_sha256_update(&c, a, n);
        dm_sha256_final(&c, out);
        dm_sha256_init(&c);
        for (size_t i = 0; i < n; i++)
            dm_sha256_update(&c, a + i, 1);
        dm_sha256_final(&c, two);
        CHECK(!memcmp(out, two, 32));
    }
}

static bool has_line(const dm_section *s, const char *text)
{
    for (int i = 0; i < s->nlines; i++)
        if (strstr(s->lines[i].text, text))
            return true;
    return false;
}

static void sum(dm_filesum *f, dm_section *s, const void *data, size_t n, const char *name)
{
    dm_filesum_init(f);
    for (size_t at = 0; at < n; at += 100) // in pieces, as a file is read
        dm_filesum_add(f, (const uint8_t *)data + at, DM_MIN(n - at, 100));
    dm_filesum_end(f);
    sec_init(s, "file", "File Check");
    dm_filesum_report(f, name, NULL, s);
    sec_finish(s);
}

// A small DS program: a header, and size bytes in all.
static void make_nds(uint8_t *d, uint32_t arm7_end, uint32_t whole, bool dsi)
{
    memset(d, 0, 0x4000);
    memcpy(d, "TEST", 4);
    memcpy(d + 12, "####", 4);
    d[0x12] = dsi ? 3 : 0;
    dm_wr32le(d + 0x20, 0x200);
    dm_wr32le(d + 0x2C, 0x100);
    dm_wr32le(d + 0x30, 0x400);
    dm_wr32le(d + 0x3C, arm7_end - 0x400);
    dm_wr32le(d + 0x80, dsi ? 0x800 : whole);
    if (dsi)
        dm_wr32le(d + 0x210, whole);
    dm_wr16le(d + 0x15E, dm_crc16(0xFFFF, d, 0x15E));
}

static void test_filecheck(void)
{
    static dm_filesum f;
    static uint8_t d[0x4000];
    dm_section s;
    char t[400];

    sum(&f, &s, "hello", 5, "a.txt");
    CHECK_EQ(f.size, 5);
    CHECK_EQ(f.crc32, 0x3610a686);
    CHECK(has_line(&s, "3610a686"));
    CHECK(has_line(&s, "5 bytes"));
    CHECK(has_line(&s, "aaf4c61ddcc5e8a2dabe")); // SHA-1, in two halves
    CHECK(has_line(&s, "de0f3b482cd9aea9434d"));
    CHECK(has_line(&s, "2cf24dba5fb0a30e26e83b2ac5b9e29e"));
    CHECK(has_line(&s, "1b161e5c1fa7425e73043362938b9824"));
    CHECK(!has_line(&s, "DS program"));
    CHECK_EQ(s.n_fail + s.n_warn, 0);
    CHECK_EQ(dm_filesum_text(&f, "a.txt", t, sizeof(t)), strlen(t));
    CHECK_STR(t, "a.txt\n5 bytes\nCRC32: 3610a686\nSHA-1: aaf4c61ddcc5e8a2dabede0f3b482cd9aea9434d\n"
                 "SHA-256: 2cf24dba5fb0a30e26e83b2ac5b9e29e1b161e5c1fa7425e73043362938b9824");
    CHECK_EQ(dm_filesum_text(&f, "a.txt", t, 100), 0);
    sec_free(&s);

    // nothing in it
    sum(&f, &s, "", 0, "a.nds");
    CHECK_EQ(s.n_fail, 1);
    CHECK(has_line(&s, "empty"));
    sec_free(&s);
    memset(d, 0xFF, sizeof(d));
    sum(&f, &s, d, sizeof(d), "a.nds");
    CHECK_EQ(s.n_fail, 1);
    CHECK(has_line(&s, "every byte is FF"));
    CHECK(has_line(&s, "16,384 bytes (16.0 KB)"));
    sec_free(&s);
    d[sizeof(d) - 1] = 0;
    sum(&f, &s, d, sizeof(d), "a.bin"); // one other byte: it holds something
    CHECK_EQ(s.n_fail, 0);
    sec_free(&s);

    // a DSi program whose DSi length makes no sense: the length of the DS part counts
    uint32_t r2, w2;
    static const uint32_t k_odd[] = { 0, 0x100, 0x8F817A73, 0xFFFFFFFF };
    for (unsigned i = 0; i < DM_ARRAY_LEN(k_odd); i++)
    {
        make_nds(d, 0x1000, 0x2000, true);
        dm_wr32le(d + 0x80, 0x1800);
        dm_wr32le(d + 0x210, k_odd[i]);
        dm_nds_length(d, &r2, &w2);
        CHECK_EQ(r2, 0x1000);
        CHECK_EQ(w2, 0x1800);
    }
    // the same bytes as another file
    dm_filesum_init(&f);
    dm_filesum_add(&f, "hello", 5);
    dm_filesum_end(&f);
    sec_init(&s, "file", "File Check");
    dm_filesum_report(&f, "b.txt", "/old/a.txt", &s);
    CHECK(has_line(&s, "The same, byte for byte, as /old/a.txt"));
    CHECK_EQ(s.n_pass, 1);
    sec_free(&s);

    // DS programs: whole, longer than needed, cut off, and damaged
    uint32_t run, whole;
    for (int dsi = 0; dsi < 2; dsi++)
    {
        make_nds(d, 0x1000, 0x2000, dsi);
        dm_nds_length(d, &run, &whole);
        CHECK_EQ(run, 0x1000);
        CHECK_EQ(whole, 0x2000);
        sum(&f, &s, d, 0x2000, "game.NDS");
        CHECK(has_line(&s, "Nothing is missing at the end"));
        CHECK_EQ(s.n_fail + s.n_warn, 0);
        CHECK_EQ(s.n_pass, 2);
        sec_free(&s);
        sum(&f, &s, d, 0x4000, "game.nds");
        CHECK_EQ(s.n_fail + s.n_warn, 0);
        sec_free(&s);
        sum(&f, &s, d, 0x1FFF, "game.nds");
        CHECK_EQ(s.n_warn, 1);
        CHECK(has_line(&s, "Cut off: 1 bytes are missing"));
        sec_free(&s);
        sum(&f, &s, d, 0xC00, "game.dsi");
        CHECK_EQ(s.n_fail, 1);
        CHECK(has_line(&s, "Cut off: 5,120 bytes"));
        sec_free(&s);
        sum(&f, &s, d, 0x1FF, "game.nds");
        CHECK_EQ(s.n_fail, 1);
        CHECK(has_line(&s, "Too short"));
        sec_free(&s);
        d[1]++;
        sum(&f, &s, d, 0x2000, "game.nds");
        CHECK_EQ(s.n_fail, 1);
        CHECK(has_line(&s, "header is damaged"));
        sec_free(&s);
    }
    // a header that has no length to go by
    make_nds(d, 0x1000, 0, false);
    dm_nds_length(d, &run, &whole);
    CHECK_EQ(whole, 0x1000);
    dm_wr32le(d + 0x3C, 0xFFFFFFFF);
    dm_wr32le(d + 0x80, 0xFFFFFFFF);
    dm_nds_length(d, &run, &whole);
    CHECK_EQ(run, 0x300);
    CHECK_EQ(whole, 0x300);
}

const tt_case history_tests[] = {
    TT_CASE(test_history_file),
    TT_CASE(test_sha256),
    TT_CASE(test_filecheck),
    { NULL, NULL },
};
