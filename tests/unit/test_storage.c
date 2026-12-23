// DS Medic - unit tests: the card's partitions and file system, the speed test and the surface scan, on the test images.
// SPDX-License-Identifier: MIT
#include <stdlib.h>
#include <unistd.h>

#include "dm_fat.h"
#include "storage.h"
#include "tt.h"

static void storage_case(const char *img_name, dm_target tgt, dm_section *s, dm_storage *st)
{
    tt_img img;
    if (!tt_img_open(&img, tt_path(img_name), false))
    {
        CHECK(0);
        return;
    }
    dm_blockdev bd;
    tt_img_bd(&img, &bd);
    dm_storage_opts o = { .count_free = true, .compare_fats = true, .chkdsk = true };
    CHECK(dm_storage_analyze(st, &bd, &o));
    sec_init(s, "sd", "Storage", 10);
    dm_storage_report(st, s, tgt);
    dm_storage_describe(st, s);
    sec_finish(s);
    tt_img_close(&img);
}

static void test_storage(void)
{
    dm_storage *st = (dm_storage *)malloc(sizeof(dm_storage));
    dm_section s;
    storage_case("fat32.img", DM_TARGET_TWL, &s, st);
    CHECK_EQ(st->rc, DM_FAT_OK);
    CHECK_EQ(tt_find(&s, "File system is FAT32"), ST_PASS);
    CHECK_EQ(tt_find(&s, "Cluster size 32 KB (recommended)"), ST_PASS);
    CHECK_EQ(tt_find(&s, "Partition aligned to 4 MB"), ST_PASS);
    CHECK_EQ(tt_find(&s, "Backup boot sector matches"), ST_PASS);
    CHECK_EQ(tt_find(&s, "File system structure is consistent"), ST_PASS);
    CHECK_EQ(s.score, 100);
    sec_free(&s);

    storage_case("fat16.img", DM_TARGET_TWL, &s, st);
    CHECK_EQ(tt_find(&s, "FAT16 - nds-bootstrap needs FAT32"), ST_WARN);
    CHECK_EQ(tt_find(&s, "Cluster size 2.0 KB - 32 KB recommended"), ST_WARN);
    CHECK_EQ(tt_find(&s, "Partition aligned to 1 MB"), ST_PASS);
    CHECK(s.score < 100 && s.score >= 75);
    sec_free(&s);

    storage_case("fat32_small.img", DM_TARGET_PICO, &s, st);
    CHECK(st->v.type_mismatch);
    CHECK_EQ(tt_find(&s, "FAT32 volume with only"), ST_WARN);
    sec_free(&s);

    storage_case("exfat.img", DM_TARGET_PICO, &s, st);
    CHECK_EQ(tt_find(&s, "Card is formatted as exFAT"), ST_FAIL);
    CHECK(s.score < 70);
    sec_free(&s);

    storage_case("fat12.img", DM_TARGET_GENERIC, &s, st);
    CHECK(st->superfloppy);
    CHECK(tt_find(&s, "No partition table") >= 0);
    sec_free(&s);
    free(st);
}

// B at any point of the card check stops it, also while the FAT copies are compared.
static void test_storage_stopped(void)
{
    static dm_blockdev bd;
    // fat32.img: big enough for several looks at B while counting and comparing
    static const char *const k_img[] = { "fat32.img", "fat16.img" };
    dm_storage *st = malloc(sizeof(dm_storage));
    for (unsigned i = 0; i < DM_ARRAY_LEN(k_img); i++)
    {
        tt_img img;
        if (!tt_img_open(&img, tt_path(k_img[i]), false))
        {
            CHECK(0);
            continue;
        }
        tt_img_bd(&img, &bd);
        tt_stop stop = { 0, 0, false };
        dm_storage_opts o = { .count_free = true, .compare_fats = true, .chkdsk = true, .cb = tt_stop_cb, .ctx = &stop };
        CHECK(dm_storage_analyze(st, &bd, &o));
        CHECK_EQ(st->fatdiff, 0);
        int steps = stop.calls;
        CHECK(steps >= (i == 0 ? 10 : 3));
        int in_compare = 0;
        for (int k = 1; k <= steps; k++)
        {
            stop = (tt_stop){ 0, k, false };
            bool done = dm_storage_analyze(st, &bd, &o);
            CHECK_EQ(done, !stop.stopped);
            in_compare += st->fatdiff == DM_FATCMP_STOPPED && st->usage_ok && !st->chk_ran;
        }
        CHECK(in_compare > 0);
        tt_img_close(&img);
    }
    free(st);
}

static void test_bench_and_scan(void)
{
    char path[256];
    snprintf(path, sizeof(path), "%s/bench_%d.tmp", getenv("DM_TESTIMG") ? getenv("DM_TESTIMG") : "build/testimg",
             (int)getpid());
    dm_bench b;
    CHECK(dm_bench_run(path, 512, NULL, NULL, &b));
    CHECK(b.ok);
    CHECK(b.verify_ok);
    CHECK(b.write_kbs > 0 && b.read_kbs > 0);
    CHECK(access(path, F_OK) != 0); // removed afterwards
    dm_section s;
    sec_init(&s, "bench", "Speed", 5);
    dm_bench_report(&b, &s);
    sec_finish(&s);
    CHECK_EQ(tt_find(&s, "Data read back matches"), ST_PASS);
    sec_free(&s);
    // corrupted read-back is detected and reported as a failure
    b.verify_ok = false;
    b.mismatch_at = 4096;
    sec_init(&s, "bench", "Speed", 5);
    dm_bench_report(&b, &s);
    sec_finish(&s);
    CHECK_EQ(tt_find(&s, "DATA CORRUPTION at byte 4096"), ST_FAIL);
    sec_free(&s);
    CHECK(!dm_bench_run("/nonexistent-dir/x/y.tmp", 64, NULL, NULL, &b));
    CHECK_STR(b.error, "cannot create test file");
    CHECK(!b.cancelled);
    // stopped with B while writing and while reading back: not a failure of the card
    for (int k = 1; k <= 32; k++)
    {
        tt_stop stop = { 0, k, false };
        CHECK(!dm_bench_run(path, 512, tt_stop_cb, &stop, &b));
        CHECK(stop.stopped);
        CHECK(b.cancelled);
        CHECK(!b.ok);
        CHECK_STR(b.error, "");
        CHECK(access(path, F_OK) != 0);
    }
    CHECK_STR(dm_speed_rating(2000, false), "Excellent");
    CHECK_STR(dm_speed_rating(100, true), "Slow");

    tt_img img;
    if (!tt_img_open(&img, tt_path("fat16.img"), false))
        return;
    dm_blockdev bd;
    tt_img_bd(&img, &bd);
    dm_scan_result r;
    CHECK(dm_surface_scan(&bd, 0, 20000, 64, NULL, NULL, &r));
    CHECK_EQ(r.sectors_read, 20000);
    CHECK_EQ(r.errors, 0);
    img.bad_lo = 12345;
    img.bad_hi = 12348;
    CHECK(dm_surface_scan(&bd, 0, 20000, 64, NULL, NULL, &r));
    CHECK_EQ(r.errors, 3);
    CHECK_EQ(r.first_error, 12345);
    sec_init(&s, "scan", "Scan", 5);
    dm_surface_report(&r, &s, "card", false);
    sec_finish(&s);
    CHECK_EQ(tt_find(&s, "3 unreadable sectors, first at 12345"), ST_FAIL);
    sec_free(&s);
    tt_img_close(&img);
    uint32_t st = 1, st2 = 1;
    uint8_t p1[100], p2[100];
    dm_pattern_fill(p1, 100, &st);
    dm_pattern_fill(p2, 100, &st2);
    CHECK(memcmp(p1, p2, 100) == 0);
}

const tt_case storage_tests[] = {
    TT_CASE(test_storage), TT_CASE(test_storage_stopped), TT_CASE(test_bench_and_scan), { NULL, NULL },
};
