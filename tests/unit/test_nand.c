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
    CHECK_STR(n->made, "2009-02-13");
    CHECK(n->launcher >= 0);
    CHECK_EQ(n->backup, -1);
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
    sec_init(&h, "nand", "NAND Health");
    sec_init(&info, "nandinfo", "NAND info");
    dm_nand_report(n, &h, &info, true);
    sec_finish(&h);
    sec_finish(&info);
    CHECK_EQ(h.n_warn + h.n_fail, 0);
    CHECK_EQ(tt_find(&h, "Partition table matches"), ST_PASS);
    CHECK_EQ(tt_find(&h, "All 6 essential files are fine"), ST_PASS);
    CHECK_EQ(tt_find(&h, "11 system titles OK (SHA-1 verified)"), ST_PASS);
    CHECK(tt_find(&h, "System version: 1.4.5U") >= 0);
    CHECK(tt_find(&info, "System version: 1.4.5U") >= 0);
    CHECK_EQ(tt_find(&h, "Unlaunch is not installed"), ST_INFO);
    CHECK(tt_find(&info, "TW**********") >= 0);  // serial masked
    CHECK(tt_find(&info, "TW1234567890") < 0);
    CHECK(tt_find(&info, "System Menu (E)") >= 0);
    CHECK(tt_find(&info, "sys/cert.sys: present, 3904 bytes") >= 0);
    CHECK(tt_find(&info, "in cert.sys: XS00000006 CA00000001 CP00000007 MS00000008 XS00000003") >= 0);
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
    CHECK(!n->unl.unprotected);
    CHECK_STR(n->unl.version, "1.8");
    dm_section h;
    sec_init(&h, "nand", "NAND Health");
    dm_nand_report(n, &h, NULL, true);
    sec_finish(&h);
    CHECK_EQ(tt_find(&h, "Missing: /sys/TWLFontTable.dat"), ST_FAIL);
    CHECK_EQ(tt_find(&h, "Blank/erased: /shared1/TWLCFG1.dat"), ST_WARN);
    CHECK_EQ(tt_find(&h, "DSiWare KGUE: SHA-1 mismatch"), ST_WARN);
    CHECK_EQ(tt_find(&h, "Unlaunch 1.8 is installed"), ST_PASS);
    CHECK_EQ(h.n_warn, 2);
    CHECK_EQ(h.n_fail, 1);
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
    const char *note;
} k_damage[] = {
    { 'd', "/sys/HWINFO_S.dat", 0, "Missing: /sys/HWINFO_S.dat", ST_FAIL, NO_START },
    { 'b', "/sys/HWINFO_S.dat", 0, "Blank/erased: /sys/HWINFO_S.dat", ST_FAIL, NO_START },
    { 'x', "/sys/HWINFO_S.dat", 0x90, "Damaged: /sys/HWINFO_S.dat", ST_FAIL, NO_START }, // the region
    { 'd', "/sys/HWINFO_N.dat", 0, "Missing: /sys/HWINFO_N.dat", ST_FAIL, NO_START },
    { 'x', "/sys/HWINFO_N.dat", 0x90, "Damaged: /sys/HWINFO_N.dat", ST_FAIL, NO_START },
    { 'x', "/sys/HWINFO_N.dat", 0x2000, NULL, ST_PASS, NULL }, // the unused rest
    { 'd', "/sys/cert.sys", 0, "Missing: /sys/cert.sys", ST_FAIL, NO_START },
    { 'x', "/sys/cert.sys", 0x300, "Damaged: /sys/cert.sys", ST_FAIL, NO_START },
    { 'x', "/sys/cert.sys", 0x700, "Damaged: /sys/cert.sys", ST_FAIL, NO_START },
    { 'x', "/sys/cert.sys", 0xDC5, "Partly damaged: /sys/cert.sys", ST_INFO, "does not need the damaged part" },
    { 'd', "/sys/TWLFontTable.dat", 0, "Missing: /sys/TWLFontTable.dat", ST_FAIL, "Without the font file" },
    { 'x', "/sys/TWLFontTable.dat", 0x90, "Damaged: /sys/TWLFontTable.dat", ST_FAIL, "Without the font file" },
    { 'x', "/sys/TWLFontTable.dat", 0x10000, "Damaged: /sys/TWLFontTable.dat", ST_FAIL, "Without the font file" },
    { 'd', "/shared1/TWLCFG0.dat", 0, "Missing: /shared1/TWLCFG0.dat", ST_WARN, "has its settings twice" },
    { 'b', "/shared1/TWLCFG1.dat", 0, "Blank/erased: /shared1/TWLCFG1.dat", ST_WARN, "has its settings twice" },
    { 'x', "/shared1/TWLCFG1.dat", 0x90, "Damaged: /shared1/TWLCFG1.dat", ST_WARN, "has its settings twice" },
    { 'x', "/shared1/TWLCFG1.dat", 0x1000, NULL, ST_PASS, NULL }, // the unused rest
    { 'd', "/sys/HWID.sgn", 0, NULL, ST_PASS, NULL },
    { 'd', "/shared2/0000", 0, NULL, ST_PASS, NULL },

    { 'd', "/title/00030017/484e4145", 0, "System Menu (launcher) title not found", ST_FAIL, NO_TITLE },
    { 'd', "/title/00030017/484e4145/content/title.tmd", 0, "System Menu (E): TMD missing", ST_FAIL, NO_TITLE },
    { 'd', "/title/0003000f/484e4341", 0, "Wi-Fi Firmware title not found", ST_FAIL, NO_TITLE },
    { 'd', "/title/0003000f/484e4c45", 0, "Version Data title not found", ST_FAIL, NO_TITLE },
    { 'd', "/title/00030005/484e4945", 0, "DSi Camera title not found", ST_FAIL, NO_TITLE },
    { 'd', TITLE_SETTINGS, 0, "System Settings is not installed", ST_WARN, NULL },
    { 'd', TITLE_SETTINGS "/content/00000004.app", 0, "System Settings (E): content missing", ST_FAIL, NO_TITLE },
    { 'd', TITLE_SETTINGS "/content/title.tmd", 0, "System Settings (E): TMD missing", ST_FAIL, NO_TITLE },
    { 'b', TITLE_SETTINGS "/content/title.tmd", 0, "System Settings (E): TMD damaged", ST_FAIL, NO_TITLE },
    { 'x', TITLE_SETTINGS "/content/00000004.app", 0x9000, "System Settings (E): SHA-1 mismatch", ST_FAIL, NULL },
    { 'd', "/title/00030015/484e4645", 0, "DSi Shop is not installed", ST_INFO, NULL },
    { 'd', TITLE_ZONE, 0, NULL, ST_PASS, NULL }, // not on every DSi
    { 'd', TITLE_ZONE "/content/00000003.app", 0, "Nintendo Zone (E): content missing", ST_FAIL, NO_TITLE },
    { 'd', "/title/0003000f/484e4841", 0, NULL, ST_PASS, NULL },
    { 'd', "/title/0003000f/484e4841/content/00000001.app", 0, "DS Cart Whitelist (A): content missing", ST_WARN, NULL },
    { 'd', "/title/00030004/4b475545/content/00000000.app", 0, "DSiWare KGUE: content missing", ST_WARN, NULL },

    { 'd', "/ticket/00030015/484e4245.tik", 0, "System Settings (E): ticket missing", ST_WARN, "without its ticket" },
    { 'd', "/ticket/00030004/4b475545.tik", 0, "DSiWare KGUE: ticket missing", ST_WARN, "without its ticket" },
    { 'd', "/ticket/00030017/484e4145.tik", 0, NULL, ST_PASS, NULL },
    { 'd', "/ticket/0003000f/484e4341.tik", 0, NULL, ST_PASS, NULL },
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
        sec_init(&h, "nand", "NAND Health");
        dm_nand_report(n, &h, NULL, true);
        sec_finish(&h);
        bool ok = (h.n_warn > 0) == (k_damage[i].st == ST_WARN) && h.n_fail == (k_damage[i].st == ST_FAIL);
        ok = ok && (!k_damage[i].line || tt_find(&h, k_damage[i].line) == (int)k_damage[i].st);
        ok = ok && (!k_damage[i].note || tt_find(&h, k_damage[i].note) >= 0);
        CHECK(ok);
        if (!ok)
        {
            fprintf(stderr, "    %c %s\n", k_damage[i].how, k_damage[i].path);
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
    sec_init(&h, "nand", "NAND Health");
    dm_nand_report(n, &h, NULL, true);
    sec_finish(&h);
    CHECK_EQ(h.n_warn, 2);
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

// The day the console was made, from the log of its tests in the factory.
static void test_nand_factory_log(void)
{
    static const char k_log[] = "/sys/log/product.log";
    static const struct
    {
        const char *log, *made;
    } k[] = {
        { "0,FINAL,OK,1.5,11/12/31,23:59,\n", "2011-12-31" },
        { "0,FINAL,START,1.5,09/02/13,10:42,\n", "" },
        { "0,FINAL,OK,1.5,05/01/01,00:12,\n", "" }, // its clock was not set
        { "0,FINAL,OK,1.5,09/13/01,10:42,\n", "" },
        { "0,FINAL,OK,1.5\n1,MIC,OK,1.5,09/02/13\n", "" },
        { "0,FINAL,OK,", "" },
        { "", "" },
    };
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
    CHECK_STR(id.made, "2009-02-13");
    spot p = find(&bd, k_log, 0, false);
    for (size_t i = 0; i < DM_ARRAY_LEN(k); i++)
    {
        uint8_t s[512] = { 0 };
        memcpy(s, k[i].log, strlen(k[i].log));
        img.npatch = 0;
        tt_img_patch(&img, p.lba, s);
        CHECK(dm_nand_identity(&bd, &id));
        CHECK_STR(id.made, k[i].made);
    }
    img.npatch = 0;
    damage(&img, &bd, 'd', k_log, 0);
    CHECK(dm_nand_identity(&bd, &id));
    CHECK(id.hwinfo_ok);
    CHECK_STR(id.made, "");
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
    sec_init(&h, "nand", "NAND");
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
    sec_init(&h, "nand", "NAND");
    dm_nand_report(n, &h, NULL, false);
    sec_finish(&h);
    CHECK_EQ(tt_find(&h, "System Menu (E): read error"), ST_FAIL);
    sec_free(&h);
    img.bad_lo = img.bad_hi = 0;

    // The first file table, then both of them
    o.compare_fats = true;
    for (int tables = 1; tables <= 2; tables++)
    {
        img.bad_lo = n->main.fat_lba;
        img.bad_hi = img.bad_lo + (tables - 1) * n->main.fat_size + 1;
        CHECK(dm_nand_analyze(n, &bd, NULL, &o));
        sec_init(&h, "nand", "NAND");
        dm_nand_report(n, &h, NULL, false);
        sec_finish(&h);
        CHECK_EQ(tt_find(&h, "System partition: the first file table cannot be read"), tables == 1 ? ST_FAIL : -1);
        CHECK_EQ(tt_find(&h, "System partition: the file table cannot be read"), tables == 2 ? ST_FAIL : -1);
        CHECK_EQ(tt_find(&h, "All 6 essential files are fine"), tables == 1 ? ST_PASS : -1);
        CHECK_EQ(tt_find(&h, "system titles OK"), tables == 1 ? ST_PASS : -1);
        CHECK_EQ(n->photo.active_copy, 0);
        sec_free(&h);
    }
    img.bad_lo = n->main.fat_lba + n->main.fat_size; // only the second one
    img.bad_hi = img.bad_lo + 1;
    CHECK(dm_nand_analyze(n, &bd, NULL, &o));
    sec_init(&h, "nand", "NAND");
    dm_nand_report(n, &h, NULL, false);
    sec_finish(&h);
    CHECK_EQ(tt_find(&h, "System partition: the second file table cannot be read"), ST_WARN);
    CHECK_EQ(h.n_fail, 0);
    sec_free(&h);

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
    sec_init(&h, "nand", "NAND");
    dm_nand_report(n, &h, NULL, false);
    sec_finish(&h);
    CHECK_EQ(h.n_warn + h.n_fail, 0);
    sec_free(&h);
    free(n);
    tt_img_close(&img);
}

// ---------------------------------------------------------------------------
// Unlaunch and homebrew titles: how the public installers put them there, and what can be left of them. Each of these was
// tried out in an emulator with the DSi's own start program and menu, see dsinand.h.

#define MENU_TMD "/title/00030017/484e4145/content/title.tmd"
#define BACKUP "/title/00030017/484e4141"
#define BACKUP_TMD BACKUP "/content/title.tmd"
#define BREW "/title/00030004/4d454443"
#define NO_START_142 "This System Menu does not start next to a backup launcher"

static void set_byte(tt_img *img, const dm_blockdev *bd, const char *path, uint32_t at, uint8_t value)
{
    spot p = find(bd, path, at, false);
    uint8_t s[512];
    CHECK(dm_bd_read(bd, p.lba, 1, s));
    s[p.off] = value;
    tt_img_patch(img, p.lba, s);
}

static const struct
{
    const char *image;
    struct
    {
        char how; // as in damage(), or '=' = this byte is set to a value
        const char *path;
        uint32_t at;
        uint8_t value;
    } change[4];
    int n_warn, n_fail;
    const char *line;
    dm_status st;
    const char *line2, *not_there;
} k_installs[] = {
    // appended to the System Menu's title.tmd (the damage in this image is another matter)
    { "dsinand_unl.img", { { 0 } }, 2, 1, "Unlaunch 1.8 is installed", ST_PASS, NULL, "System Menu (E)" },
    // the newer installer
    { "dsinand_new.img", { { 0 } }, 0, 0, "Unlaunch 2.0 is installed", ST_PASS, "1 homebrew title, not signed",
      "backup launcher" },
    // the same when it was uninstalled, but is kept as a backup
    { "dsinand_new.img", { { '=', MENU_TMD, 0x190, 'H' } }, 1, 0, "Unlaunch is kept as a backup launcher", ST_PASS,
      "1 homebrew title, but no Unlaunch", "is installed" },
    // only the folder is left
    { "dsinand_new.img", { { '=', MENU_TMD, 0x190, 'H' }, { 'd', BACKUP_TMD, 0, 0 } }, 1, 0, "Unlaunch is not installed",
      ST_INFO, NULL, "backup launcher" },
    // the changed letter without Unlaunch: the DSi does not start
    { "dsinand_new.img", { { 'd', BACKUP, 0, 0 } }, 1, 1, "System Menu (E): TMD changed for Unlaunch, which is gone", ST_FAIL,
      NO_TITLE, "is installed" },
    // the System Menu is damaged, and the DSi starts Unlaunch
    { "dsinand_new.img", { { 'b', MENU_TMD, 0, 0 } }, 0, 1, "System Menu (E): TMD damaged", ST_FAIL,
      "Unlaunch 2.0 is installed", NULL },
    { "dsinand_new.img", { { 'd', "/title/00030017/484e4145", 0, 0 } }, 0, 1, "System Menu (launcher) title not found", ST_FAIL,
      "Unlaunch 2.0 is installed", NULL },
    // System Menu 1.4.2
    { "dsinand_new.img", { { '=', MENU_TMD, 0x1DC, 4 } }, 0, 1, NO_START_142, ST_FAIL, "Unlaunch 2.0 is installed", NULL },
    { "dsinand_new.img", { { '=', MENU_TMD, 0x1DC, 4 }, { '=', MENU_TMD, 0x190, 'H' } }, 1, 1, NO_START_142, ST_FAIL,
      "Unlaunch is kept", NULL },
    { "dsinand.img", { { '=', MENU_TMD, 0x1DC, 4 } }, 0, 0, "Unlaunch is not installed", ST_INFO, NULL, "next to" },
    // another program in its place ("not-unlaunch.dsi" of the same installer): name, checksum
    { "dsinand_new.img", { { '=', BACKUP_TMD, 0x208, 'X' }, { '=', BACKUP_TMD, 0x366, 0xBC }, { '=', BACKUP_TMD, 0x367, 0xA9 } },
      1, 0, "Another program is in the backup launcher's folder", ST_INFO, NULL, "System Menu (E)" },
    // a development console has only the backup launcher
    { "dsinand_new.img", { { '=', "/sys/HWINFO_S.dat", 0xA0, 'A' } }, 0, 0, "Unlaunch 2.0 is installed", ST_PASS, NULL,
      "System Menu" },
    // homebrew titles and tickets
    { "dsinand_new.img", { { 'x', BREW "/content/00000000.app", 0x3000, 0 } }, 1, 0, "DSiWare MEDC: SHA-1 mismatch", ST_WARN,
      NULL, NULL },
    { "dsinand_new.img", { { 'b', BREW "/content/title.tmd", 0, 0 } }, 1, 0, "DSiWare MEDC: TMD damaged", ST_WARN, NULL, NULL },
    { "dsinand_new.img", { { 'd', "/ticket/00030004/4b475545.tik", 0, 0 } }, 0, 0, "1 title has no ticket", ST_INFO, NULL,
      "ticket missing" },
    // what came with the console has Nintendo's signature
    { "dsinand_new.img",
      { { '=', TITLE_SETTINGS "/content/title.tmd", 1, 0 }, { '=', TITLE_SETTINGS "/content/title.tmd", 3, 0 },
        { '=', TITLE_SETTINGS "/content/title.tmd", 0x140, 0 } },
      0, 1, "System Settings (E): TMD damaged", ST_FAIL, NULL, NULL },
};

static void test_nand_unlaunch(void)
{
    static dm_blockdev bd;
    static const dm_nand_opts o = { .verify_hashes = true, .include_dsiware = true };
    dm_nand *n = (dm_nand *)malloc(sizeof(dm_nand));
    const char *open = "";
    tt_img img;
    for (size_t i = 0; i < DM_ARRAY_LEN(k_installs); i++)
    {
        if (strcmp(open, k_installs[i].image) != 0)
        {
            if (open[0])
                tt_img_close(&img);
            open = k_installs[i].image;
            CHECK(tt_img_open(&img, tt_path(open), true));
            tt_img_bd(&img, &bd);
        }
        img.npatch = 0;
        for (int k = 0; k < 4 && k_installs[i].change[k].how; k++)
        {
            if (k_installs[i].change[k].how == '=')
                set_byte(&img, &bd, k_installs[i].change[k].path, k_installs[i].change[k].at, k_installs[i].change[k].value);
            else
                damage(&img, &bd, k_installs[i].change[k].how, k_installs[i].change[k].path, k_installs[i].change[k].at);
        }
        CHECK(dm_nand_analyze(n, &bd, NULL, &o));
        dm_section h;
        sec_init(&h, "nand", "NAND Health");
        dm_nand_report(n, &h, NULL, true);
        sec_finish(&h);
        bool ok = h.n_warn == k_installs[i].n_warn && h.n_fail == k_installs[i].n_fail;
        ok = ok && tt_find(&h, k_installs[i].line) == (int)k_installs[i].st;
        ok = ok && (!k_installs[i].line2 || tt_find(&h, k_installs[i].line2) >= 0);
        ok = ok && (!k_installs[i].not_there || tt_find(&h, k_installs[i].not_there) < 0);
        CHECK(ok);
        if (!ok)
        {
            fprintf(stderr, "    install %d: %s\n", (int)i, k_installs[i].line);
            tt_dump(&h);
        }
        sec_free(&h);
    }

    // not write-protected: the attribute is in the file's folder entry
    img.npatch = 0;
    spot p = find(&bd, BACKUP_TMD, 0, true);
    uint8_t s[512];
    CHECK(dm_bd_read(&bd, p.lba, 1, s));
    CHECK_EQ(s[p.off + 11] & DM_ATTR_RO, DM_ATTR_RO);
    s[p.off + 11] &= (uint8_t)~DM_ATTR_RO;
    tt_img_patch(&img, p.lba, s);
    CHECK(dm_nand_analyze(n, &bd, NULL, &o));
    CHECK(n->unl.installed && n->unl.unprotected);
    dm_section h, info;
    sec_init(&h, "nand", "NAND Health");
    sec_init(&info, "nandinfo", "NAND info");
    dm_nand_report(n, &h, &info, true);
    CHECK_EQ(tt_find(&h, "Unlaunch's file is not write-protected"), ST_WARN);
    CHECK(tt_find(&info, "11 system, 2 DSiWare") >= 0);
    CHECK(tt_find(&info, "Backup launcher (HNAA)") >= 0);
    sec_free(&h);
    sec_free(&info);

    // something in the unused start of the partition table: the DSi does not mind
    img.npatch = 0;
    CHECK(dm_bd_read(&bd, 0, 1, s));
    s[0] = 1;
    tt_img_patch(&img, 0, s);
    CHECK(dm_nand_analyze(n, &bd, NULL, &o));
    sec_init(&h, "nand", "NAND Health");
    dm_nand_report(n, &h, NULL, true);
    CHECK_EQ(tt_find(&h, "The boot area of the partition table is not empty"), ST_INFO);
    CHECK_EQ(h.n_warn + h.n_fail, 0);
    sec_free(&h);
    free(n);
    tt_img_close(&img);
}

static void test_tmd(void)
{
    uint8_t f[0x208 + 0x700] = { 0 };
    dm_tmd t;
    bool unlaunch;
    char version[8];
    // nothing in it, and too short
    CHECK(!dm_tmd_parse(f, 0x208, &t));
    CHECK(!dm_tmd_program(f, sizeof(f), &unlaunch, version) || !unlaunch);
    CHECK(!dm_tmd_program(f, 0x208, &unlaunch, version));
    f[0x1DF] = 1;
    CHECK(!dm_tmd_parse(f, 0x207, &t));
    CHECK(dm_tmd_parse(f, 0x208, &t));
    CHECK(!t.has_signature);
    f[0x140] = 'R'; // who signed it, but no signature
    CHECK(!dm_tmd_parse(f, 0x208, &t));
    dm_wr32be(f, 0x00010001);
    CHECK(dm_tmd_parse(f, 0x208, &t));
    CHECK(t.has_signature);
    // as it comes from Nintendo's server: the certificates behind it are no program
    dm_wr32be(f + 0x208, 0x00010001);
    memset(f + 0x20C, 0x5A, 0x100);
    CHECK(!dm_tmd_program(f, sizeof(f), &unlaunch, version));
    // a program with another name, and an Unlaunch that is not one of the public ones
    memset(f + 0x208, 0, 0x700);
    memcpy(f + 0x208, "SOMETHING", 9);
    dm_wr16le(f + 0x208 + 0x15E, dm_crc16(0xFFFF, f + 0x208, 0x15E));
    CHECK(dm_tmd_program(f, sizeof(f), &unlaunch, version));
    CHECK(!unlaunch);
    memcpy(f + 0x208, "UNLAUNCH.DSI", 12);
    CHECK(!dm_tmd_program(f, sizeof(f), &unlaunch, version)); // the checksum is wrong
    dm_wr16le(f + 0x208 + 0x15E, dm_crc16(0xFFFF, f + 0x208, 0x15E));
    CHECK(dm_tmd_program(f, sizeof(f), &unlaunch, version));
    CHECK(unlaunch);
    CHECK_STR(version, "");

    char buf[32];
    CHECK_STR(dm_title_name(0x00030017, 0x484E4150, buf, sizeof(buf)), "System Menu (P)");
    CHECK_STR(dm_title_name(0x00030004, 0x4B475545, buf, sizeof(buf)), "DSiWare KGUE");
}

const tt_case nand_tests[] = {
    TT_CASE(test_nand_clean), TT_CASE(test_nand_stopped), TT_CASE(test_nand_damaged), TT_CASE(test_nand_bad_mbr_and_io),
    TT_CASE(test_nand_one_damage), TT_CASE(test_nand_settings), TT_CASE(test_nand_factory_log), TT_CASE(test_nand_3ds), TT_CASE(test_nand_unlaunch),
    TT_CASE(test_tmd),
    { NULL, NULL },
};
