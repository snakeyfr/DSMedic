// DS Medic - unit tests: the game card test.
// SPDX-License-Identifier: MIT
#include "gamecard.h"
#include "hash.h"
#include "tt.h"

static void made_up(uint8_t h[512])
{
    memset(h, 0, 512);
    memcpy(h, "MEDIC TEST\0\0ADME01", 18);
    h[0x2D] = 0x10;
    dm_wr16le(h + 0x15C, 0xCF56);
    dm_wr16le(h + 0x15E, dm_crc16(0xFFFF, h, 0x15E));
}

static const char *report(const dm_gamecard *g, dm_section *s)
{
    sec_init(s, "slots", "Slots", 1);
    dm_gamecard_report(g, s);
    return s->nlines ? s->lines[0].text : "";
}

static void test_gamecard(void)
{
    uint8_t h[512], bad[512];
    dm_section s;
    dm_gamecard g = { 0 };
    CHECK_EQ(dm_gamecard_status(&g), ST_NONE);
    CHECK_STR(report(&g, &s), "");
    sec_free(&s);

    // clean
    made_up(h);
    for (int i = 0; i < 96; i++)
        dm_gamecard_add(&g, h);
    CHECK_EQ(dm_gamecard_status(&g), ST_PASS);
    CHECK_STR(g.game.title, "MEDIC TEST");
    CHECK_STR(g.game.gamecode, "ADME");
    CHECK_STR(report(&g, &s), "Game card test: all 96 reads were right");
    sec_free(&s);

    // one wrong bit, where the checksum covers it and where it does not
    memcpy(bad, h, 512);
    bad[0x20] ^= 1;
    dm_gamecard_add(&g, bad);
    CHECK_EQ(g.wrong, 1);
    CHECK_EQ(dm_gamecard_status(&g), ST_WARN);
    CHECK_STR(report(&g, &s), "Game card test: 1 of 97 reads was wrong");
    sec_free(&s);
    memcpy(bad, h, 512);
    bad[0x1F0] ^= 0x80;
    dm_gamecard_add(&g, bad);
    CHECK_EQ(g.wrong, 2);
    CHECK_EQ(g.silent, 0);
    CHECK_STR(report(&g, &s), "Game card test: 2 of 98 reads were wrong");
    sec_free(&s);

    // the first reads are wrong, and then a right one
    dm_gamecard late = { 0 };
    bad[0x21] ^= 4;
    dm_gamecard_add(&late, bad);
    memset(bad, 0xFF, 512);
    dm_gamecard_add(&late, bad);
    CHECK_EQ(late.silent, 1);
    dm_gamecard_add(&late, h);
    CHECK_EQ(dm_gamecard_status(&late), ST_WARN);
    CHECK_EQ(late.reads, 3);

    // nothing comes back
    dm_gamecard none = { 0 };
    dm_gamecard_add(&none, bad);
    memset(bad, 0, 512);
    dm_gamecard_add(&none, bad);
    CHECK_EQ(dm_gamecard_status(&none), ST_FAIL);
    CHECK_EQ(none.silent, 2);
    CHECK_STR(report(&none, &s), "Game card test: the card could not be read");
    CHECK_EQ(s.lines[0].status, ST_WARN); // the card's fault, not the console's
    CHECK_STR(s.lines[1].text, "Nothing came back from it.");
    sec_free(&s);
}

const tt_case gamecard_tests[] = { TT_CASE(test_gamecard), { NULL, NULL } };
