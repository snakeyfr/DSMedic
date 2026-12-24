// DS Medic - unit tests: the Read Test, on a card with places that cannot be read.
// SPDX-License-Identifier: MIT
#include <stdlib.h>

#include "readtest.h"
#include "tt.h"

typedef struct
{
    tt_img img;
    uint32_t bad_lo, bad_hi; // never readable
    uint32_t shaky;          // this sector fails the first time
    int shaky_reads;
    uint32_t reads[4];       // sectors read in each quarter of the card
} card;

static bool card_read(void *ctx, uint32_t sector, uint32_t count, void *buf)
{
    card *c = ctx;
    dm_blockdev bd;
    tt_img_bd(&c->img, &bd);
    if (sector < c->bad_hi && sector + count > c->bad_lo)
        return false;
    if (c->shaky && sector <= c->shaky && sector + count > c->shaky && c->shaky_reads++ == 0)
        return false;
    c->reads[(uint64_t)sector * 4 / bd.num_sectors] += count;
    return dm_bd_read(&bd, sector, count, buf);
}

static card g_card;

static bool open_card(dm_blockdev *bd)
{
    memset(&g_card, 0, sizeof(g_card));
    if (!tt_img_open(&g_card.img, tt_path("fat16.img"), true))
        return false;
    tt_img_bd(&g_card.img, bd);
    *bd = (dm_blockdev){ card_read, &g_card, bd->num_sectors, NULL };
    return true;
}

static int line(const dm_readtest *r, const char *text)
{
    dm_section s;
    sec_init(&s, "t", "t");
    dm_readtest_report(r, &s);
    int st = tt_find(&s, text);
    sec_free(&s);
    return st;
}

static void test_healthy_card(void)
{
    dm_blockdev bd;
    if (!open_card(&bd))
        return;
    dm_readtest r;
    CHECK(dm_readtest_run(&bd, true, NULL, NULL, &r));
    CHECK_EQ(r.done, bd.num_sectors);
    CHECK_EQ(r.total, bd.num_sectors);
    CHECK_EQ(r.bad + r.second_try, 0);
    CHECK_EQ(dm_readtest_status(&r), ST_PASS);
    CHECK_EQ(line(&r, "Every sector of the card could be read"), ST_PASS);

    // only what is in use: a small part of this card, which is nearly empty
    memset(g_card.reads, 0, sizeof(g_card.reads));
    CHECK(dm_readtest_run(&bd, false, NULL, NULL, &r));
    CHECK_EQ(r.done, r.total);
    CHECK(r.total > 0 && r.total < bd.num_sectors / 2);
    CHECK_EQ(g_card.reads[3], 0);
    CHECK_EQ(line(&r, "Everything in use could be read"), ST_PASS);
    tt_img_close(&g_card.img);
}

// The driver of a flashcart does not say how big the card is.
static void test_unknown_size(void)
{
    dm_blockdev bd;
    if (!open_card(&bd))
        return;
    const uint32_t size = bd.num_sectors;
    dm_readtest r;
    bd.num_sectors = 0;
    CHECK(dm_readtest_run(&bd, true, NULL, NULL, &r));
    CHECK(r.to_fs_end);
    CHECK(r.total <= size && r.total + 64 > size); // this file system fills the image
    CHECK_EQ(r.done, r.total);
    CHECK_EQ(line(&r, "Every sector up to the end of the file system could be read"), ST_PASS);
    tt_img_close(&g_card.img);
}

static void test_bad_places(void)
{
    dm_blockdev bd;
    if (!open_card(&bd))
        return;
    dm_fat *v = malloc(sizeof(*v));
    dm_readtest r;
    CHECK_EQ(dm_fat_mount_auto(v, &bd, NULL), DM_FAT_OK);

    // three sectors in a file: both tests find exactly these, and that they are in use
    dm_fat_dir d;
    dm_fat_dirent e;
    CHECK(dm_fat_opendir(v, 0, &d));
    while (dm_fat_readdir(&d, &e) == 1 && ((e.attr & DM_ATTR_DIR) || e.size < 1))
        ;
    g_card.bad_lo = dm_fat_clus_lba(v, e.cluster);
    g_card.bad_hi = g_card.bad_lo + DM_MIN(3, v->sec_per_clus);
    const uint32_t bad = g_card.bad_hi - g_card.bad_lo;
    for (int whole = 0; whole < 2; whole++)
    {
        CHECK(dm_readtest_run(&bd, whole, NULL, NULL, &r));
        CHECK_EQ(r.bad, bad);
        CHECK_EQ(r.bad_used, bad);
        CHECK_EQ(r.done, r.total);
        CHECK_EQ(dm_readtest_status(&r), ST_FAIL);
        CHECK_EQ(line(&r, "cannot be read"), ST_FAIL);
    }

    // in free space: only the test of the whole card finds them
    g_card.bad_lo = bd.num_sectors - 5;
    g_card.bad_hi = bd.num_sectors - 3;
    CHECK(dm_readtest_run(&bd, false, NULL, NULL, &r));
    CHECK_EQ(r.bad, 0);
    CHECK(dm_readtest_run(&bd, true, NULL, NULL, &r));
    CHECK_EQ(r.bad, 2);
    CHECK_EQ(r.bad_used, 0);

    // half of the card is gone: it does not wait for every one of them
    g_card.bad_lo = bd.num_sectors / 2;
    g_card.bad_hi = bd.num_sectors;
    CHECK(dm_readtest_run(&bd, true, NULL, NULL, &r));
    CHECK(r.gave_up && r.bad >= DM_READTEST_GIVE_UP && r.bad < DM_READTEST_GIVE_UP + DM_READTEST_BLOCK);
    CHECK_EQ(dm_readtest_status(&r), ST_FAIL);

    // one that fails once
    g_card.bad_lo = g_card.bad_hi = 0;
    g_card.shaky = bd.num_sectors / 3;
    CHECK(dm_readtest_run(&bd, true, NULL, NULL, &r));
    CHECK_EQ(r.bad, 0);
    CHECK_EQ(r.second_try, 1);
    CHECK_EQ(line(&r, "1 place could only be read the second time"), ST_WARN);
    free(v);
    tt_img_close(&g_card.img);
}

static void test_no_result(void)
{
    dm_blockdev bd;
    if (!open_card(&bd))
        return;
    dm_readtest r;
    tt_stop stop = { .stop_at = 5 };
    CHECK(dm_readtest_run(&bd, true, tt_stop_cb, &stop, &r)); // B: what was read until then counts
    CHECK(r.stopped && r.done > 0 && r.done < r.total);
    CHECK_EQ(dm_readtest_status(&r), ST_INFO);
    CHECK(line(&r, "Every sector") < 0);

    // no file system: its files cannot be found, but the whole card can be read
    memset(g_card.img.mem, 0, 512 * 64);
    CHECK(!dm_readtest_run(&bd, false, NULL, NULL, &r));
    CHECK(r.error[0] && !r.ran);
    CHECK_EQ(dm_readtest_status(&r), ST_SKIP);
    CHECK(dm_readtest_run(&bd, true, NULL, NULL, &r));
    CHECK_EQ(dm_readtest_status(&r), ST_PASS);
    bd.num_sectors = 0;
    CHECK(!dm_readtest_run(&bd, true, NULL, NULL, &r));
    CHECK(r.error[0]);
    CHECK_EQ(dm_readtest_status(&r), ST_SKIP);
    tt_img_close(&g_card.img);
}

const tt_case readtest_tests[] = {
    TT_CASE(test_healthy_card), TT_CASE(test_unknown_size), TT_CASE(test_bad_places), TT_CASE(test_no_result),
    { NULL, NULL },
};
