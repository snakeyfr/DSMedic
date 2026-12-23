// DS Medic - DSi NAND analysis tests on synthetic plaintext NAND images.
// SPDX-License-Identifier: MIT
#include <stdlib.h>

#include "dsinand.h"
#include "hash.h"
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
    CHECK_EQ(n->ntitles, 12);
    CHECK_EQ(n->n_dsiware, 1);
    CHECK_EQ(n->n_system, 11);
    CHECK_EQ(n->gone, 0);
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
        CHECK(!n->titles[i].ticket_missing);
    }
    for (int i = 0; i < n->nsys; i++)
        CHECK_EQ(n->sys[i].state, DM_FILE_GOOD);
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
    CHECK_EQ(tt_find(&h, "All 6 essential files are fine"), ST_PASS);
    CHECK_EQ(tt_find(&h, "11 system titles OK (SHA-1 verified)"), ST_PASS);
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
        CHECK(steps >= 20); // table, free space, files, 4 parts of the fonts, titles, 12 titles, the end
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
    CHECK_EQ(tt_find(&h, "Blank/erased: /shared1/TWLCFG1.dat"), ST_WARN);
    CHECK_EQ(tt_find(&h, "DSiWare KGUE: SHA-1 mismatch"), ST_WARN);
    CHECK_EQ(tt_find(&h, "Unlaunch installed (1.8)"), ST_PASS);
    CHECK_EQ(h.score, 69); // two warnings and a failure
    CHECK_EQ(h.status, ST_FAIL);
    sec_free(&h);
    free(n);
    tt_img_close(&img);
}

// ---------------------------------------------------------------------------
// one damaged file at a time

// Where a byte of a file is on the NAND, or where its folder entry is.
typedef struct
{
    uint32_t lba, off;
} spot;

static spot find(const dm_blockdev *bd, const char *path, uint32_t at, bool entry)
{
    spot s = { 0, 0 };
    dm_fat *v = malloc(sizeof(*v));
    dm_fat_dirent e;
    if (dm_fat_mount(v, bd, DM_DSI_P0_LBA, DM_DSI_P0_SIZE) == DM_FAT_OK && dm_fat_lookup(v, path, &e))
    {
        uint32_t c = e.cluster;
        for (uint32_t i = at / v->cluster_bytes; i && !entry; i--)
            c = dm_fat_next(v, c, 0);
        s.lba = entry ? e.ent_lba : dm_fat_clus_lba(v, c) + at % v->cluster_bytes / 512;
        s.off = entry ? e.ent_off : at % 512;
    }
    CHECK(s.lba != 0);
    free(v);
    return s;
}

// how: 'x' = one byte is changed, 'b' = the first sector is blank, 'd' = deleted (a file, or a folder with all in it)
static void damage(tt_img *img, const dm_blockdev *bd, char how, const char *path, uint32_t at)
{
    spot p = find(bd, path, at, how == 'd');
    uint8_t s[512];
    CHECK(dm_bd_read(bd, p.lba, 1, s));
    if (how == 'b')
        memset(s, 0xFF, sizeof(s));
    else if (how == 'd')
        s[p.off] = 0xE5;
    else
        s[p.off] ^= 0x55;
    tt_img_patch(img, p.lba, s);
}

#define TITLE_SETTINGS "/title/00030015/484e4245"
#define TITLE_ZONE "/title/00030005/484e4a45"
#define NO_START "own menu does not start without this file"
#define NO_TITLE "Without this title the DSi's own menu stops with an error"

// What the DSi's own menu does with each of these was tried out in an emulator, see dsinand.h. The check has to agree
// with it.
static const struct
{
    char how;
    const char *path;
    uint32_t at;
    const char *line; // NULL = nothing to worry about
    dm_status st;
    int points;
    const char *note;
} k_damage[] = {
    { 'd', "/sys/HWINFO_S.dat", 0, "Missing: /sys/HWINFO_S.dat", ST_FAIL, 40, NO_START },
    { 'b', "/sys/HWINFO_S.dat", 0, "Blank/erased: /sys/HWINFO_S.dat", ST_FAIL, 40, NO_START },
    { 'x', "/sys/HWINFO_S.dat", 0x90, "Damaged: /sys/HWINFO_S.dat", ST_FAIL, 40, NO_START }, // the region
    { 'd', "/sys/HWINFO_N.dat", 0, "Missing: /sys/HWINFO_N.dat", ST_FAIL, 40, NO_START },
    { 'x', "/sys/HWINFO_N.dat", 0x90, "Damaged: /sys/HWINFO_N.dat", ST_FAIL, 40, NO_START },
    { 'x', "/sys/HWINFO_N.dat", 0x2000, NULL, ST_PASS, 0, NULL }, // the unused rest
    { 'd', "/sys/cert.sys", 0, "Missing: /sys/cert.sys", ST_FAIL, 40, NO_START },
    { 'x', "/sys/cert.sys", 0x300, "Damaged: /sys/cert.sys", ST_FAIL, 40, NO_START },
    { 'x', "/sys/cert.sys", 0xDC5, "Damaged: /sys/cert.sys", ST_FAIL, 40, NO_START },
    { 'd', "/sys/TWLFontTable.dat", 0, "Missing: /sys/TWLFontTable.dat", ST_FAIL, 20, "Without the font file" },
    { 'x', "/sys/TWLFontTable.dat", 0x90, "Damaged: /sys/TWLFontTable.dat", ST_FAIL, 20, "Without the font file" },
    { 'x', "/sys/TWLFontTable.dat", 0x10000, "Damaged: /sys/TWLFontTable.dat", ST_FAIL, 20, "Without the font file" },
    { 'd', "/shared1/TWLCFG0.dat", 0, "Missing: /shared1/TWLCFG0.dat", ST_WARN, 4, "has its settings twice" },
    { 'b', "/shared1/TWLCFG1.dat", 0, "Blank/erased: /shared1/TWLCFG1.dat", ST_WARN, 4, "has its settings twice" },
    { 'x', "/shared1/TWLCFG1.dat", 0x90, "Damaged: /shared1/TWLCFG1.dat", ST_WARN, 4, "has its settings twice" },
    { 'x', "/shared1/TWLCFG1.dat", 0x1000, NULL, ST_PASS, 0, NULL }, // the unused rest
    { 'd', "/sys/HWID.sgn", 0, NULL, ST_PASS, 0, NULL },
    { 'd', "/shared2/0000", 0, NULL, ST_PASS, 0, NULL },

    { 'd', "/title/00030017/484e4145", 0, "System Menu (launcher) title not found", ST_FAIL, 40, NO_TITLE },
    { 'd', "/title/00030017/484e4145/content/title.tmd", 0, "System Menu (E): TMD missing", ST_FAIL, 40, NO_TITLE },
    { 'd', "/title/0003000f/484e4341", 0, "Wi-Fi Firmware title not found", ST_FAIL, 40, NO_TITLE },
    { 'd', "/title/0003000f/484e4c45", 0, "Version Data title not found", ST_FAIL, 40, NO_TITLE },
    { 'd', "/title/00030005/484e4945", 0, "DSi Camera title not found", ST_FAIL, 40, NO_TITLE },
    { 'd', TITLE_SETTINGS, 0, "System Settings is not installed", ST_WARN, 10, NULL },
    { 'd', TITLE_SETTINGS "/content/00000004.app", 0, "System Settings (E): content missing", ST_FAIL, 40, NO_TITLE },
    { 'd', TITLE_SETTINGS "/content/title.tmd", 0, "System Settings (E): TMD missing", ST_FAIL, 40, NO_TITLE },
    { 'b', TITLE_SETTINGS "/content/title.tmd", 0, "System Settings (E): TMD damaged", ST_FAIL, 40, NO_TITLE },
    { 'x', TITLE_SETTINGS "/content/00000004.app", 0x9000, "System Settings (E): SHA-1 mismatch", ST_FAIL, 15, NULL },
    { 'd', "/title/00030015/484e4645", 0, "DSi Shop is not installed", ST_INFO, 0, NULL },
    { 'd', TITLE_ZONE, 0, NULL, ST_PASS, 0, NULL }, // not on every DSi
    { 'd', TITLE_ZONE "/content/00000003.app", 0, "Nintendo Zone (E): content missing", ST_FAIL, 40, NO_TITLE },
    { 'd', "/title/0003000f/484e4841", 0, NULL, ST_PASS, 0, NULL },
    { 'd', "/title/0003000f/484e4841/content/00000001.app", 0, "DS Cart Whitelist (A): content missing", ST_WARN, 4, NULL },
    { 'd', "/title/00030004/4b475545/content/00000000.app", 0, "DSiWare KGUE: content missing", ST_WARN, 4, NULL },

    { 'd', "/ticket/00030015/484e4245.tik", 0, "System Settings (E): ticket missing", ST_WARN, 4, "without its ticket" },
    { 'd', "/ticket/00030004/4b475545.tik", 0, "DSiWare KGUE: ticket missing", ST_WARN, 4, "without its ticket" },
    { 'd', "/ticket/00030017/484e4145.tik", 0, NULL, ST_PASS, 0, NULL },
    { 'd', "/ticket/0003000f/484e4341.tik", 0, NULL, ST_PASS, 0, NULL },
};

static void test_nand_one_damage(void)
{
    static dm_blockdev bd;
    tt_img img;
    if (!tt_img_open(&img, tt_path("dsinand.img"), true))
    {
        CHECK(0);
        return;
    }
    tt_img_bd(&img, &bd);
    dm_nand *n = (dm_nand *)malloc(sizeof(dm_nand));
    static const dm_nand_opts o = { .verify_hashes = true, .include_dsiware = true };
    for (size_t i = 0; i < DM_ARRAY_LEN(k_damage); i++)
    {
        img.npatch = 0;
        damage(&img, &bd, k_damage[i].how, k_damage[i].path, k_damage[i].at);
        CHECK(dm_nand_analyze(n, &bd, NULL, &o));
        dm_section h;
        sec_init(&h, "nand", "NAND Health", 30);
        dm_nand_report(n, &h, NULL, true);
        sec_finish(&h);
        int score = 100 - k_damage[i].points;
        if (k_damage[i].st == ST_FAIL || k_damage[i].st == ST_WARN) // the most that a section with one of these gets
            score = DM_MIN(score, k_damage[i].st == ST_FAIL ? 69 : 95);
        bool ok = h.score == score && (h.n_warn > 0) == (k_damage[i].st == ST_WARN) &&
                  h.n_fail == (k_damage[i].st == ST_FAIL);
        ok = ok && (!k_damage[i].line || tt_find(&h, k_damage[i].line) == (int)k_damage[i].st);
        ok = ok && (!k_damage[i].note || tt_find(&h, k_damage[i].note) >= 0);
        CHECK(ok);
        if (!ok)
        {
            fprintf(stderr, "    %c %s: score %d\n", k_damage[i].how, k_damage[i].path, h.score);
            tt_dump(&h);
        }
        sec_free(&h);
    }

    // both settings files: the DSi starts its first-time setup
    img.npatch = 0;
    damage(&img, &bd, 'b', "/shared1/TWLCFG0.dat", 0);
    damage(&img, &bd, 'x', "/shared1/TWLCFG1.dat", 0x90);
    CHECK(dm_nand_analyze(n, &bd, NULL, &o));
    dm_section h;
    sec_init(&h, "nand", "NAND Health", 30);
    dm_nand_report(n, &h, NULL, true);
    sec_finish(&h);
    CHECK_EQ(h.score, 92);
    CHECK_EQ(h.n_fail, 0);
    CHECK(tt_find(&h, "starts its first-time setup") >= 0);
    CHECK(tt_find(&h, "has its settings twice") < 0);
    sec_free(&h);

    // without the SHA-1 of the large files, their insides are not looked at
    static const dm_nand_opts quick = { 0 };
    img.npatch = 0;
    damage(&img, &bd, 'x', "/sys/TWLFontTable.dat", 0x10000);
    CHECK(dm_nand_analyze(n, &bd, NULL, &quick));
    CHECK_EQ(n->sys[2].state, DM_FILE_GOOD);
    free(n);
    tt_img_close(&img);
}

// ---------------------------------------------------------------------------
// which settings count: language and favourite colour

static void set_settings(tt_img *img, const dm_blockdev *bd, const char *path, uint8_t counter, uint8_t language)
{
    spot p = find(bd, path, 0, false);
    uint8_t s[512];
    CHECK(dm_bd_read(bd, p.lba, 1, s));
    s[0x81] = counter;
    s[0x8E] = language;
    dm_sha1_ctx c;
    dm_sha1_init(&c);
    dm_sha1_update(&c, s + 0x88, 0x128);
    dm_sha1_final(&c, s);
    tt_img_patch(img, p.lba, s);
}

static void test_nand_settings(void)
{
    static const char *const cfg[2] = { "/shared1/TWLCFG0.dat", "/shared1/TWLCFG1.dat" };
    static dm_blockdev bd;
    tt_img img;
    if (!tt_img_open(&img, tt_path("dsinand.img"), false))
    {
        CHECK(0);
        return;
    }
    tt_img_bd(&img, &bd);
    dm_nand_ident id;
    CHECK(dm_nand_identity(&bd, &id));
    CHECK(id.hwinfo_ok && id.settings_ok);
    CHECK_STR(id.serial, "TW1234567890");
    CHECK_STR(id.sysver, "1.4.5U");
    CHECK_EQ(id.region, 1);
    CHECK_EQ(id.language, 1);
    CHECK_EQ(id.color, 11);

    // French in the first file and German in the second: the one that was written last counts
    static const struct
    {
        uint8_t counter[2];
        int language;
    } k_newer[] = { { { 5, 4 }, 2 }, { { 4, 5 }, 3 }, { { 0, 0x7F }, 2 }, { { 0x7F, 0 }, 3 }, { { 9, 9 }, 2 } };
    for (size_t i = 0; i < DM_ARRAY_LEN(k_newer); i++)
    {
        img.npatch = 0;
        for (int k = 0; k < 2; k++)
            set_settings(&img, &bd, cfg[k], k_newer[i].counter[k], (uint8_t)(2 + k));
        CHECK(dm_nand_identity(&bd, &id));
        CHECK(id.settings_ok);
        CHECK_EQ(id.language, k_newer[i].language);
    }
    // a damaged one does not count
    for (int k = 0; k < 2; k++)
    {
        img.npatch = 0;
        set_settings(&img, &bd, cfg[k], 9, 4);
        damage(&img, &bd, 'x', cfg[!k], 0x90);
        CHECK(dm_nand_identity(&bd, &id));
        CHECK(id.settings_ok);
        CHECK_EQ(id.language, 4);
    }
    damage(&img, &bd, 'b', cfg[1], 0);
    CHECK(dm_nand_identity(&bd, &id));
    CHECK(id.hwinfo_ok);
    CHECK(!id.settings_ok);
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
    TT_CASE(test_nand_one_damage), TT_CASE(test_nand_settings), TT_CASE(test_nand_3ds), TT_CASE(test_unlaunch_markers),
    { NULL, NULL },
};
