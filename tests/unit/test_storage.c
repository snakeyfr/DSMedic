// DS Medic - unit tests: the card's partitions and file system, on the test images, and the speed test.
// SPDX-License-Identifier: MIT
#include <stdlib.h>
#include <unistd.h>

#include "dm_fat.h"
#include "rig.h"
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
    sec_init(s, "sd", "Storage");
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
    CHECK_EQ(tt_find(&s, "The file system is FAT32"), ST_PASS);
    CHECK_EQ(tt_find(&s, "Cluster size 32 KB, as dsi.cfw.guide recommends"), ST_PASS);
    CHECK_EQ(tt_find(&s, "The backup boot sector matches"), ST_PASS);
    CHECK_EQ(tt_find(&s, "Marked as safely removed, no errors noted"), ST_PASS);
    CHECK_EQ(tt_find(&s, "The FAT copies are identical"), ST_PASS);
    CHECK_EQ(tt_find(&s, "File system structure is consistent"), ST_PASS);
    CHECK_EQ(s.n_warn + s.n_fail, 0);
    sec_free(&s);

    storage_case("fat16.img", DM_TARGET_TWL, &s, st);
    CHECK_EQ(tt_find(&s, "The file system is FAT16"), ST_PASS); // right for a card of up to 2 GB
    CHECK_EQ(tt_find(&s, "Cluster size 2.0 KB (dsi.cfw.guide recommends 32 KB)"), ST_INFO);
    CHECK_EQ(s.n_warn + s.n_fail, 0);
    sec_free(&s);

    storage_case("fat32_small.img", DM_TARGET_PICO, &s, st);
    CHECK(st->v.type_mismatch);
    CHECK_EQ(tt_find(&s, "FAT32 with only"), ST_WARN);
    CHECK(tt_find(&s, "dsi.cfw.guide") < 0); // the guide is for TWiLight Menu++
    sec_free(&s);

    storage_case("exfat.img", DM_TARGET_PICO, &s, st);
    CHECK_EQ(tt_find(&s, "The card is formatted as exFAT"), ST_FAIL);
    CHECK_EQ(s.n_fail, 1);
    sec_free(&s);

    storage_case("fat12.img", DM_TARGET_GENERIC, &s, st);
    CHECK(st->superfloppy);
    CHECK(tt_find(&s, "No partition table") >= 0);
    sec_free(&s);
    free(st);
}

// Analyses an image whose changes stay in memory, and writes the report.
static void storage_of(const dm_blockdev *bd, dm_storage *st, dm_section *s)
{
    dm_storage_opts o = { .count_free = true, .compare_fats = true, .chkdsk = false };
    CHECK(dm_storage_analyze(st, bd, &o));
    sec_init(s, "sd", "Storage");
    dm_storage_report(st, s, DM_TARGET_TWL);
    sec_finish(s);
}

static void test_storage_marks(void)
{
    static rig r;
    dm_storage *st = malloc(sizeof(dm_storage));
    dm_section s;
    if (!rig_open(&r, "fat32.img", false))
    {
        CHECK(0);
        free(st);
        return;
    }
    dm_storage_opts none = { 0 };
    CHECK(dm_storage_analyze(st, &r.bd, &none));
    const uint32_t boot = st->v.part_lba, info = boot + st->v.fsinfo_sector, backup = boot + st->v.backup_boot;

    // Linux marks a card it has mounted in the boot sector, Windows in the FAT
    static const uint8_t k_dirty = 1, k_error = 2;
    rig_poke(&r, boot, 65, &k_dirty, 1);
    storage_of(&r.bd, st, &s);
    CHECK_EQ(tt_find(&s, "The card was not safely removed (dirty flag)"), ST_WARN);
    CHECK_EQ(s.n_warn, 1);
    sec_free(&s);
    rig_poke(&r, boot, 65, &k_error, 1);
    storage_of(&r.bd, st, &s);
    CHECK_EQ(tt_find(&s, "A computer noted read or write errors on this card"), ST_WARN);
    CHECK_EQ(s.n_warn, 1);
    sec_free(&s);
    rig_reset(&r);

    rig_poke(&r, info, 0, "XXXX", 4);
    storage_of(&r.bd, st, &s);
    CHECK_EQ(tt_find(&s, "The FSInfo sector is damaged"), ST_WARN);
    CHECK_EQ(s.n_warn, 1);
    sec_free(&s);
    rig_reset(&r);

    rig_poke(&r, backup, 3, "BROKEN!!", 8);
    storage_of(&r.bd, st, &s);
    CHECK_EQ(tt_find(&s, "The backup boot sector differs from the first one"), ST_INFO); // harmless
    CHECK_EQ(s.n_warn + s.n_fail, 0);
    sec_free(&s);
    rig_reset(&r);

    // the first partition is not FAT, the second one is: FatFs takes that one
    uint8_t mbr[512];
    CHECK(dm_bd_read(&r.bd, 0, 1, mbr));
    uint8_t two[32];
    memcpy(two + 16, mbr + 446, 16);
    memset(two, 0, 16);
    two[4] = 0x83;                        // a Linux partition
    dm_wr32le(two + 8, boot + st->v.part_sectors);
    dm_wr32le(two + 12, 2048);
    rig_poke(&r, 0, 446, two, sizeof(two));
    storage_of(&r.bd, st, &s);
    CHECK_EQ(st->rc, DM_FAT_OK);
    CHECK_EQ(st->part_index, 1);
    CHECK_EQ(st->v.part_lba, boot);
    CHECK_EQ(tt_find(&s, "The file system is FAT32"), ST_PASS);
    sec_free(&s);
    rig_close(&r);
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

static void test_bench(void)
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
    sec_init(&s, "bench", "Speed");
    dm_bench_report(&b, &s);
    sec_finish(&s);
    CHECK_EQ(tt_find(&s, "The file read back is the same as the one written"), ST_PASS);
    sec_free(&s);
    // corrupted read-back is detected and reported as a failure
    b.verify_ok = false;
    b.mismatch_at = 4096;
    sec_init(&s, "bench", "Speed");
    dm_bench_report(&b, &s);
    sec_finish(&s);
    CHECK_EQ(tt_find(&s, "The file read back is not the same (from byte 4096)"), ST_FAIL);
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
    uint32_t st = 1, st2 = 1;
    uint8_t p1[100], p2[100];
    dm_pattern_fill(p1, 100, &st);
    dm_pattern_fill(p2, 100, &st2);
    CHECK(memcmp(p1, p2, 100) == 0);
}

const tt_case storage_tests[] = {
    TT_CASE(test_storage), TT_CASE(test_storage_marks), TT_CASE(test_storage_stopped), TT_CASE(test_bench), { NULL, NULL },
};
