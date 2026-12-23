// DS Medic - unit tests: the fake card test, with pretend cards of every kind.
// SPDX-License-Identifier: MIT
#include <stdlib.h>

#include "capacity.h"
#include "tt.h"

#define SECTORS 131072u // fat32_small.img: 64 MB

typedef struct
{
    uint8_t *mem;
    uint32_t says;           // sectors that the card says it has, 0: as many as there are
    uint32_t real;           // sectors from here on do not exist: what is written there is lost
    uint32_t repeats;        // the card starts again from the beginning after so many sectors
    uint32_t bad_lo, bad_hi; // cannot be read or written
    bool read_only;          // takes every write and keeps none
    struct
    {
        uint32_t lba;
        uint8_t data[512];
    } last[16]; // a buffer that hides the loss of what was written last
    int nlast, buffered;
    long writes;
} pretend;

static bool card_read(void *ctx, uint32_t sector, uint32_t count, void *buf)
{
    pretend *p = ctx;
    for (uint32_t i = 0; i < count; i++)
    {
        uint32_t s = sector + i;
        uint8_t *out = (uint8_t *)buf + i * 512;
        if (s >= SECTORS || (s >= p->bad_lo && s < p->bad_hi))
            return false;
        if (p->repeats)
            s %= p->repeats;
        if (s < p->real)
            memcpy(out, p->mem + s * 512, 512);
        else
        {
            memset(out, 0, 512);
            for (int k = 0; k < p->buffered; k++)
                if (p->last[k].lba == s)
                    memcpy(out, p->last[k].data, 512);
        }
    }
    return true;
}

static bool card_write(void *ctx, uint32_t sector, uint32_t count, const void *buf)
{
    pretend *p = ctx;
    for (uint32_t i = 0; i < count; i++)
    {
        uint32_t s = sector + i;
        p->writes++;
        if (s >= SECTORS || (s >= p->bad_lo && s < p->bad_hi))
            return false;
        if (p->repeats)
            s %= p->repeats;
        if (p->read_only)
            continue;
        if (s < p->real)
            memcpy(p->mem + s * 512, (const uint8_t *)buf + i * 512, 512);
        else if (p->buffered)
        {
            int k = p->nlast++ % p->buffered;
            p->last[k].lba = s;
            memcpy(p->last[k].data, (const uint8_t *)buf + i * 512, 512);
        }
    }
    return true;
}

static uint8_t *g_good, *g_mem; // the card before the test, and now

static bool load(void)
{
    tt_img img;
    if (!g_good && tt_img_open(&img, tt_path("fat32_small.img"), true))
    {
        g_good = malloc(SECTORS * 512u);
        g_mem = malloc(SECTORS * 512u);
        if (g_good && g_mem && img.size == SECTORS * 512u)
            memcpy(g_good, img.mem, SECTORS * 512u);
        tt_img_close(&img);
    }
    CHECK(g_good && g_mem);
    return g_good && g_mem;
}

// Runs the test on this card. It must be as before afterwards, whatever kind of card it is.
static bool run(pretend *p, dm_capacity *c, dm_section *s)
{
    p->mem = g_mem;
    if (!p->real)
        p->real = SECTORS;
    memcpy(g_mem, g_good, SECTORS * 512u);
    const dm_blockdev bd = { card_read, p, p->says ? p->says : SECTORS, card_write };
    bool ok = dm_capacity_test(&bd, 0x1234567u, NULL, NULL, c);
    CHECK(memcmp(g_mem, g_good, SECTORS * 512u) == 0);
    sec_init(s, "storage", "SD Card", 1);
    dm_capacity_report(c, s);
    return ok;
}

static const char *line(const dm_section *s, int i)
{
    return i < s->nlines ? s->lines[i].text : "";
}

static void test_real_card(void)
{
    if (!load())
        return;
    dm_capacity c;
    dm_section s;
    pretend good = { 0 };
    CHECK(run(&good, &c, &s));
    CHECK(c.ran && !c.cancelled);
    CHECK_EQ(c.lost, 0);
    CHECK(c.places > 900);
    CHECK(c.last_good > SECTORS - 1024); // the very end was tested
    CHECK_EQ(c.sectors, SECTORS);
    CHECK_EQ(dm_capacity_real(&c), 0);
    CHECK_EQ(good.writes, c.places * 2);
    CHECK(strstr(line(&s, 1), "Not a fake card: "));
    CHECK_EQ(s.lines[1].status, ST_PASS);
    CHECK(dm_capacity_whole(&c));
    sec_free(&s);

    // The card says it has 64 GB, but only the first 64 MB are in use: nothing is known about the rest.
    pretend partly = { .says = SECTORS * 1000 };
    CHECK(run(&partly, &c, &s));
    CHECK_EQ(c.lost, 0);
    CHECK_EQ(c.sectors, SECTORS * 1000);
    CHECK_EQ(c.tested, SECTORS);
    CHECK(!dm_capacity_whole(&c));
    CHECK(strstr(line(&s, 1), "The first 64.0 MB are real: "));
    CHECK_STR(line(&s, 2), "The card says it has 62.5 GB. The rest is not in use and was not tested.");
    sec_free(&s);
}

static void test_fake_cards(void)
{
    if (!load())
        return;
    dm_capacity c;
    dm_section s;
    // what is written above 16 MB is lost
    pretend lost = { .real = 32768 };
    CHECK(run(&lost, &c, &s));
    CHECK(c.lost > c.places / 2);
    CHECK(dm_capacity_real(&c) > 32768 - 512 && dm_capacity_real(&c) < 32768);
    CHECK_STR(line(&s, 1), "Fake card: it holds about 15.9 MB, not 64.0 MB");
    CHECK_EQ(s.lines[1].status, ST_FAIL);
    sec_free(&s);
    // a clever one still knows the last sectors that were written there
    pretend clever = { .real = 32768, .buffered = 16 };
    CHECK(run(&clever, &c, &s));
    CHECK(dm_capacity_real(&c) > 32768 - 512 && dm_capacity_real(&c) < 40000);
    sec_free(&s);
    // starts again from the beginning after 32 MB: found with the first place, before it can do harm
    pretend again = { .repeats = 65536 };
    CHECK(run(&again, &c, &s));
    CHECK_EQ(c.repeats, 65536);
    CHECK_EQ(c.places, 1);
    CHECK_EQ(again.writes, 2);
    CHECK_STR(line(&s, 1), "Fake card: it holds about 32.0 MB, not 64.0 MB");
    sec_free(&s);
    // the same with an odd size: here only places that were overwritten can show it, and nothing may be harmed either
    pretend odd = { .repeats = 50000 };
    CHECK(run(&odd, &c, &s));
    sec_free(&s);
}

static void test_failing_cards(void)
{
    if (!load())
        return;
    dm_capacity c;
    dm_section s;
    // a bad stretch in the middle: failing, not fake
    pretend bad = { .bad_lo = 60000, .bad_hi = 61000 };
    CHECK(run(&bad, &c, &s));
    CHECK(c.lost > 0 && c.lost < 20);
    CHECK_EQ(dm_capacity_real(&c), 0);
    CHECK(strstr(line(&s, 1), "test places on the card lost their data"));
    sec_free(&s);
    // one bad place at the very end is no proof of a fake
    pretend end = { .bad_lo = SECTORS - 8, .bad_hi = SECTORS };
    CHECK(run(&end, &c, &s));
    CHECK_EQ(dm_capacity_real(&c), 0);
    sec_free(&s);
    // worn out: it says yes to everything and keeps nothing
    pretend worn = { .read_only = true };
    CHECK(run(&worn, &c, &s));
    CHECK_EQ(c.lost, c.places);
    CHECK_STR(line(&s, 1), "The card keeps nothing that is written to it");
    sec_free(&s);
    // the file system cannot be read
    pretend dead = { .bad_lo = 0, .bad_hi = 1 };
    CHECK(!run(&dead, &c, &s));
    CHECK_STR(c.error, "The card's file system cannot be read.");
    CHECK_EQ(s.nlines, 0);
    sec_free(&s);
}

typedef struct
{
    int calls, stop_at;
    bool wrong; // a percentage out of range, or going back
    int pct;
} stopper;

static bool stop_cb(void *ctx, int pct, const char *what)
{
    stopper *t = ctx;
    t->wrong |= !what || pct < t->pct || pct > 100;
    t->pct = pct;
    return ++t->calls < t->stop_at;
}

static void test_stopped(void)
{
    if (!load())
        return;
    // while it looks for places, writes, reads
    for (int at = 1; at < 3200; at += 311)
    {
        dm_capacity c;
        stopper t = { .stop_at = at };
        pretend p = { .mem = g_mem, .real = SECTORS };
        const dm_blockdev bd = { card_read, &p, SECTORS, card_write };
        memcpy(g_mem, g_good, SECTORS * 512u);
        bool ok = dm_capacity_test(&bd, 7, stop_cb, &t, &c);
        CHECK(memcmp(g_mem, g_good, SECTORS * 512u) == 0);
        CHECK(ok == !c.cancelled && c.ran == ok);
        CHECK(!t.wrong);
    }
    free(g_good);
    free(g_mem);
    g_good = g_mem = NULL;
}

const tt_case capacity_tests[] = {
    TT_CASE(test_real_card), TT_CASE(test_fake_cards), TT_CASE(test_failing_cards), TT_CASE(test_stopped), { NULL, NULL },
};
