// DS Medic - DSi NAND analysis tests on synthetic plaintext NAND images.
// SPDX-License-Identifier: MIT
#include <stdlib.h>

#include "dsinand.h"
#include "tt.h"

static const dm_nand_opts full = { .verify_hashes = true, .include_dsiware = true, .run_chkdsk = true, .compare_fats = true };

static dm_nand *analyze(tt_img *img, const char *name, const uint8_t *raw0, const dm_nand_opts *o)
{
    if (!tt_img_open(img, tt_path(name), false))
        return NULL;
    static dm_blockdev bd;
    tt_img_bd(img, &bd);
    dm_nand *n = (dm_nand *)malloc(sizeof(dm_nand));
    CHECK(dm_nand_analyze(n, &bd, raw0, o));
    return n;
}

static void test_nand_clean(void)
{
    tt_img img;
    dm_nand *n = analyze(&img, "dsinand.img", NULL, &full);
    if (!n)
    {
        CHECK(0);
        return;
    }
    CHECK(n->mbr_ok);
    CHECK(n->mbr_layout_ok);
    CHECK(n->boot_code_zero);
    CHECK_EQ(n->main_rc, DM_FAT_OK);
    CHECK_EQ(n->photo_rc, DM_FAT_OK);
    CHECK_EQ(n->main.type, DM_FS_FAT16);
    CHECK_EQ(n->photo.type, DM_FS_FAT12);
    CHECK(n->hwinfo_ok);
    CHECK_EQ(n->region, 1);
    CHECK_STR(n->serial, "TW1234567890");
    CHECK_EQ(n->launcher_tid, 0x484E4145);
    CHECK_EQ(n->region_letter, 'E');
    CHECK_EQ(n->ntitles, 6);
    CHECK_EQ(n->n_dsiware, 1);
    CHECK_EQ(n->n_system, 5);
    CHECK_STR(n->sysver, "1.4.5U");
    CHECK(n->launcher_found);
    CHECK(!n->unl.installed);
    for (int i = 0; i < n->ntitles; i++)
    {
        CHECK(n->titles[i].tmd_ok);
        CHECK(n->titles[i].content_present);
        CHECK(n->titles[i].size_ok);
        CHECK(n->titles[i].hash_checked);
        CHECK(n->titles[i].hash_ok);
    }
    CHECK_EQ(n->photo_count, 3);
    CHECK(n->devkp_present);
    CHECK_EQ(n->devkp_size, 0);
    CHECK_EQ(n->sysmenu_log_lines, 3);
    CHECK_STR(n->sysmenu_log_last, "ERR 0x12 launcher");
    CHECK(n->main_chk_ran);
    CHECK_EQ(n->main_chk.cross_links + n->main_chk.lost_clusters + n->main_chk.bad_chains, 0);
    CHECK_EQ(n->main_fatdiff, 0);

    dm_section h, info;
    sec_init(&h, "nand", "NAND Health", 30);
    sec_init(&info, "nandinfo", "NAND info", 0);
    dm_nand_report(n, &h, &info, true);
    sec_finish(&h);
    sec_finish(&info);
    CHECK_EQ(h.score, 100);
    CHECK_EQ(tt_find(&h, "Partition table matches"), ST_PASS);
    CHECK_EQ(tt_find(&h, "All 6 essential files present"), ST_PASS);
    CHECK_EQ(tt_find(&h, "5 system titles OK (SHA-1 verified)"), ST_PASS);
    CHECK(tt_find(&h, "System version: 1.4.5U") >= 0);
    CHECK(tt_find(&info, "System version: 1.4.5U") >= 0);
    CHECK_EQ(tt_find(&h, "Unlaunch is not installed"), ST_INFO);
    CHECK(tt_find(&info, "TW**********") >= 0);  // serial masked
    CHECK(tt_find(&info, "TW1234567890") < 0);
    CHECK(tt_find(&info, "System Menu (E)") >= 0);
    sec_free(&h);
    sec_free(&info);
    free(n);
    tt_img_close(&img);
}

// B at any point of the check stops it: it never ends as a "finished" check
// that calls the titles it did not get to damaged.
static void test_nand_stopped(void)
{
    static dm_blockdev bd;
    tt_img img;
    if (!tt_img_open(&img, tt_path("dsinand.img"), false))
    {
        CHECK(0);
        return;
    }
    tt_img_bd(&img, &bd);
    dm_nand *n = (dm_nand *)malloc(sizeof(dm_nand));
    for (int thorough = 0; thorough < 2; thorough++)
    {
        dm_nand_opts o = full;
        tt_stop st = { 0, 0, false };
        o.run_chkdsk = thorough;
        o.cb = tt_stop_cb;
        o.ctx = &st;
        CHECK(dm_nand_analyze(n, &bd, NULL, &o));
        int steps = st.calls;
        CHECK(steps >= 9); // table, free space, titles, 6 titles
        for (int k = 1; k <= steps; k++)
        {
            st = (tt_stop){ 0, k, false };
            bool done = dm_nand_analyze(n, &bd, NULL, &o);
            CHECK_EQ(done, !st.stopped);
            CHECK_EQ(st.stopped, k < steps); // only the last call, "Done", is too late
        }
    }
    free(n);
    tt_img_close(&img);
}

static void test_nand_damaged(void)
{
    tt_img img;
    dm_nand *n = analyze(&img, "dsinand_unl.img", NULL, &full);
    if (!n)
    {
        CHECK(0);
        return;
    }
    CHECK(n->unl.installed);
    CHECK(n->unl.patches);
    CHECK_STR(n->unl.version, "1.8");
    dm_section h;
    sec_init(&h, "nand", "NAND Health", 30);
    dm_nand_report(n, &h, NULL, true);
    sec_finish(&h);
    CHECK_EQ(tt_find(&h, "Missing: /sys/TWLFontTable.dat"), ST_FAIL);
    CHECK_EQ(tt_find(&h, "Blank/erased: /shared1/TWLCFG1.dat"), ST_FAIL);
    CHECK_EQ(tt_find(&h, "DSiWare KGUE: SHA-1 mismatch"), ST_WARN);
    CHECK_EQ(tt_find(&h, "Unlaunch installed (1.8)"), ST_PASS);
    CHECK(h.score < 50);
    CHECK_EQ(h.status, ST_FAIL);
    sec_free(&h);
    free(n);
    tt_img_close(&img);
}

static void test_nand_bad_mbr_and_io(void)
{
    tt_img img;
    if (!tt_img_open(&img, tt_path("dsinand.img"), false))
        return;
    dm_blockdev bd;
    tt_img_bd(&img, &bd);
    uint8_t s[512];
    CHECK(dm_bd_read(&bd, 0, 1, s));
    s[0x1BE + 8] ^= 0x10; // corrupt partition 0 start
    tt_img_patch(&img, 0, s);
    dm_nand *n = (dm_nand *)malloc(sizeof(dm_nand));
    dm_nand_opts o = { .verify_hashes = true };
    CHECK(dm_nand_analyze(n, &bd, NULL, &o));
    CHECK(n->mbr_ok);
    CHECK(!n->mbr_layout_ok);
    dm_section h;
    sec_init(&h, "nand", "NAND", 30);
    dm_nand_report(n, &h, NULL, false);
    sec_finish(&h);
    CHECK_EQ(tt_find(&h, "Partition table differs"), ST_FAIL);
    sec_free(&h);
    img.npatch = 0;

    // I/O error inside the launcher content -> read error reported
    CHECK(dm_nand_analyze(n, &bd, NULL, &o));
    int li = -1;
    for (int i = 0; i < n->ntitles; i++)
        if (n->titles[i].tid_high == 0x00030017)
            li = i;
    CHECK(li >= 0);
    dm_fat_dirent e;
    CHECK(dm_fat_lookup(&n->main, "/title/00030017/484e4145/content/00000002.app", &e));
    uint32_t lba = n->main.data_lba + (e.cluster - 2) * n->main.sec_per_clus + 40;
    img.bad_lo = lba;
    img.bad_hi = lba + 1;
    CHECK(dm_nand_analyze(n, &bd, NULL, &o));
    CHECK(n->titles[li].read_error);
    sec_init(&h, "nand", "NAND", 30);
    dm_nand_report(n, &h, NULL, false);
    sec_finish(&h);
    CHECK_EQ(tt_find(&h, "System Menu (E): read error"), ST_FAIL);
    sec_free(&h);
    img.bad_lo = img.bad_hi = 0;

    // Unreadable sector 0 entirely
    img.bad_lo = 0;
    img.bad_hi = 1;
    CHECK(dm_nand_analyze(n, &bd, NULL, &o));
    CHECK(!n->mbr_ok);
    img.bad_lo = img.bad_hi = 0;
    free(n);
    tt_img_close(&img);
}

static void test_nand_3ds(void)
{
    uint8_t raw0[512] = { 0 };
    memcpy(raw0 + 0x100, "NCSD", 4);
    tt_img img;
    dm_nand *n = analyze(&img, "dsinand.img", raw0, &full);
    if (!n)
        return;
    CHECK(n->is_3ds);
    dm_section h;
    sec_init(&h, "nand", "NAND", 30);
    dm_nand_report(n, &h, NULL, false);
    sec_finish(&h);
    CHECK_EQ(h.score, -1);
    sec_free(&h);
    free(n);
    tt_img_close(&img);
}

static void test_unlaunch_markers(void)
{
    uint8_t t[0x10000];
    memset(t, 0, sizeof(t));
    dm_unlaunch u;
    dm_unlaunch_detect(t, 520, &u);
    CHECK(!u.installed);
    t[0x190] = 0x47;
    dm_unlaunch_detect(t, 520, &u);
    CHECK(u.installed && u.safe_install && u.patches);
    t[0x190] = 0x48;
    dm_wr32le(t + 0xB07C, 0x17484E41);
    dm_unlaunch_detect(t, 0xC000, &u);
    CHECK(u.installed && u.patches);
    CHECK_STR(u.version, "1.9");
    memset(t + 0xB07C, 0, 4);
    dm_unlaunch_detect(t, 0xC000, &u);
    CHECK(u.installed && !u.patches);
    CHECK_STR(u.version, "unknown");
    char buf[32];
    CHECK_STR(dm_title_name(0x00030017, 0x484E4150, buf, sizeof(buf)), "System Menu (P)");
    CHECK_STR(dm_title_name(0x00030004, 0x4B475545, buf, sizeof(buf)), "DSiWare KGUE");
}

const tt_case nand_tests[] = {
    TT_CASE(test_nand_clean), TT_CASE(test_nand_stopped), TT_CASE(test_nand_damaged), TT_CASE(test_nand_bad_mbr_and_io),
    TT_CASE(test_nand_3ds), TT_CASE(test_unlaunch_markers), { NULL, NULL },
};
