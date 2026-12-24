// DS Medic - unit tests: the headers of .nds files and GBA cartridges, and Setup Check's look at the card's files.
// SPDX-License-Identifier: MIT
#include <stdlib.h>

#include "carts.h"
#include "dm_fat.h"
#include "hash.h"
#include "storage.h"
#include "tt.h"

static uint8_t *nds_hdr(void)
{
    static uint8_t h[0x200];
    memset(h, 0, sizeof(h));
    memcpy(h, "DSMEDIC", 7);
    memcpy(h + 12, "####", 4);
    h[0x12] = 0x02;
    dm_wr32le(h + 0x2C, 0x1000);
    dm_wr16le(h + 0x15C, 0xCF56);
    dm_wr16le(h + 0x15E, dm_crc16(0xFFFF, h, 0x15E));
    return h;
}

static void test_headers(void)
{
    dm_nds_header nh;
    uint8_t *h = nds_hdr();
    CHECK(dm_nds_header_parse(h, 0x200, &nh));
    CHECK_STR(nh.title, "DSMEDIC");
    CHECK(nh.homebrew);
    CHECK_STR(dm_unitcode_name(nh.unitcode), "DS + DSi enhanced");
    h[5] ^= 1;
    CHECK(!dm_nds_header_parse(h, 0x200, &nh));
    CHECK(!nh.hdr_crc_ok);

    uint8_t g[0xC0];
    memset(g, 0, sizeof(g));
    memcpy(g + 0xA0, "POKEMON EMER", 12);
    memcpy(g + 0xAC, "BPEE", 4);
    memcpy(g + 0xB0, "01", 2);
    g[0xB2] = 0x96;
    uint8_t sum = 0;
    for (int i = 0xA0; i <= 0xBC; i++)
        sum = (uint8_t)(sum + g[i]);
    g[0xBD] = (uint8_t)(-(sum + 0x19));
    dm_gba_header gh;
    CHECK(dm_gba_header_parse(g, &gh));
    CHECK(gh.checksum_ok);
    CHECK_STR(gh.gamecode, "BPEE");
    g[0xBD] ^= 0xFF;
    dm_gba_header_parse(g, &gh);
    CHECK(!gh.checksum_ok);
    memset(g, 0xFF, sizeof(g));
    CHECK(!dm_gba_header_parse(g, &gh));
}

typedef struct
{
    dm_fat *v;
} fatvfs;

static bool v_stat(void *ctx, const char *path, uint32_t *size, bool *is_dir)
{
    dm_fat_dirent e;
    if (!dm_fat_lookup(((fatvfs *)ctx)->v, path, &e))
        return false;
    *size = e.size;
    *is_dir = (e.attr & DM_ATTR_DIR) != 0;
    return true;
}

static int32_t v_read(void *ctx, const char *path, uint32_t off, void *buf, uint32_t len)
{
    dm_fat_dirent e;
    if (!dm_fat_lookup(((fatvfs *)ctx)->v, path, &e))
        return -1;
    return dm_fat_read(((fatvfs *)ctx)->v, &e, off, buf, len);
}

static bool v_list(void *ctx, const char *dir, int idx, char *name, size_t len, uint32_t *size, bool *is_dir)
{
    dm_fat_dirent d, e;
    dm_fat *v = ((fatvfs *)ctx)->v;
    if (!dm_fat_lookup(v, dir, &d))
        return false;
    dm_fat_dir it;
    dm_fat_opendir(v, d.cluster, &it);
    int i = 0;
    while (dm_fat_readdir(&it, &e) == 1)
    {
        if (i++ == idx)
        {
            dm_strlcpy(name, e.name, len);
            *size = e.size;
            *is_dir = (e.attr & DM_ATTR_DIR) != 0;
            return true;
        }
    }
    return false;
}

static void test_setup(void)
{
    tt_img img;
    if (!tt_img_open(&img, tt_path("fat32.img"), false))
        return;
    dm_blockdev bd;
    tt_img_bd(&img, &bd);
    dm_fat *v = (dm_fat *)malloc(sizeof(dm_fat));
    CHECK_EQ(dm_fat_mount_auto(v, &bd, NULL), DM_FAT_OK);
    fatvfs ctx = { v };
    dm_vfs fs = { v_stat, v_read, v_list, &ctx, NULL };

    dm_section s;
    dm_setup_opts o = { .target = DM_TARGET_PICO };
    sec_init(&s, "setup", "Setup");
    dm_setup_check(&fs, &o, &s);
    sec_finish(&s);
    CHECK_EQ(tt_find(&s, "Pico Launcher (_picoboot.nds) OK"), ST_PASS);
    CHECK_EQ(tt_find(&s, "Pico Loader ARM7 present"), ST_PASS);
    CHECK(tt_find(&s, "biosnds7.rom") >= 0);
    CHECK_EQ(s.n_warn + s.n_fail, 0);
    sec_free(&s);

    dm_setup_opts t = { .target = DM_TARGET_TWL, .nand_known = true, .unlaunch_installed = true, .dsi_mode = true };
    sec_init(&s, "setup", "Setup");
    dm_setup_check(&fs, &t, &s);
    sec_finish(&s);
    CHECK_EQ(tt_find(&s, "TWiLight main menu OK"), ST_PASS);
    CHECK_EQ(tt_find(&s, "BOOT.NDS (Unlaunch target) OK"), ST_PASS);
    CHECK_EQ(tt_find(&s, "nds-bootstrap release OK"), ST_PASS);
    CHECK_EQ(tt_find(&s, "Unlaunch is installed"), ST_PASS);
    CHECK_EQ(tt_find(&s, "No NAND backup found"), ST_WARN);
    sec_free(&s);

    // TWiLight Menu++ on a DS Lite flashcart: no NAND, no brick advice
    dm_setup_opts lite = { .target = DM_TARGET_TWL };
    sec_init(&s, "setup", "Setup");
    dm_setup_check(&fs, &lite, &s);
    sec_finish(&s);
    CHECK_EQ(tt_find(&s, "BOOT.NDS (TWiLight launcher) OK"), ST_PASS);
    CHECK_EQ(tt_find(&s, "No NAND on this console: nothing to back up"), ST_INFO);
    CHECK(tt_find(&s, "No NAND backup found") < 0);
    CHECK(tt_find(&s, "Unlaunch") < 0);
    CHECK_EQ(s.n_warn + s.n_fail, 0);
    sec_free(&s);

    // a DSi running TWiLight in DS mode still gets the NAND advice
    dm_setup_opts dsmode = { .target = DM_TARGET_TWL, .dsi_family = true };
    sec_init(&s, "setup", "Setup");
    dm_setup_check(&fs, &dsmode, &s);
    sec_finish(&s);
    CHECK_EQ(tt_find(&s, "BOOT.NDS (Unlaunch target) OK"), ST_PASS);
    CHECK_EQ(tt_find(&s, "No NAND backup found"), ST_WARN);
    sec_free(&s);

    // 3DS: the DSi NAND backup advice does not apply
    dm_setup_opts n3ds = { .target = DM_TARGET_TWL, .dsi_family = true, .is_3ds = true, .dsi_mode = true };
    sec_init(&s, "setup", "Setup");
    dm_setup_check(&fs, &n3ds, &s);
    sec_finish(&s);
    CHECK_EQ(tt_find(&s, "3DS: keep a GodMode9 NAND backup on your computer"), ST_INFO);
    CHECK(tt_find(&s, "No NAND backup found") < 0);
    sec_free(&s);

    // A card without any of the files
    tt_img img2;
    if (tt_img_open(&img2, tt_path("fat16.img"), false))
    {
        dm_blockdev bd2;
        tt_img_bd(&img2, &bd2);
        dm_fat *v2 = (dm_fat *)malloc(sizeof(dm_fat));
        CHECK_EQ(dm_fat_mount_auto(v2, &bd2, NULL), DM_FAT_OK);
        fatvfs c2 = { v2 };
        dm_vfs fs2 = { v_stat, v_read, v_list, &c2, NULL };
        sec_init(&s, "setup", "Setup");
        dm_setup_check(&fs2, &o, &s);
        sec_finish(&s);
        CHECK_EQ(tt_find(&s, "Pico Launcher (_picoboot.nds) missing"), ST_FAIL);
        CHECK_EQ(tt_find(&s, "/_pico folder missing"), ST_FAIL);
        sec_free(&s);
        free(v2);
        tt_img_close(&img2);
    }
    free(v);
    tt_img_close(&img);
}

// A DSpico's card in memory: its menu file with this banner title, or nothing at all. What is there is hidden.
typedef struct
{
    const char *title; // NULL: an empty card
    uint8_t menu[0x1000];
} pico_card;

static bool pico_stat(void *ctx, const char *path, uint32_t *size, bool *is_dir)
{
    const pico_card *c = ctx;
    *is_dir = !strcmp(path, "/_pico");
    *size = *is_dir ? 0 : sizeof(c->menu);
    return c->title && (*is_dir || !strcmp(path, "/_picoboot.nds"));
}

static int32_t pico_read(void *ctx, const char *path, uint32_t off, void *buf, uint32_t len)
{
    const pico_card *c = ctx;
    if (strcmp(path, "/_picoboot.nds") || off > sizeof(c->menu) || len > sizeof(c->menu) - off)
        return -1;
    memcpy(buf, c->menu + off, len);
    return (int32_t)len;
}

static bool pico_hidden(void *ctx, const char *path)
{
    uint32_t size;
    bool is_dir;
    return pico_stat(ctx, path, &size, &is_dir);
}

static void pico_check(const char *title, bool on_dspico, dm_section *s)
{
    static pico_card c;
    memset(&c, 0, sizeof(c));
    c.title = title;
    memcpy(c.menu, nds_hdr(), 0x200);
    dm_wr32le(c.menu + 0x68, 0x400);
    dm_wr16le(c.menu + 0x15E, dm_crc16(0xFFFF, c.menu, 0x15E));
    c.menu[0x400] = 1; // the banner's version
    for (size_t i = 0; title && title[i]; i++)
        c.menu[0x400 + 0x340 + 2 * i] = (uint8_t)title[i];
    dm_vfs fs = { pico_stat, pico_read, NULL, &c, pico_hidden };
    dm_setup_opts o = { .target = DM_TARGET_PICO, .on_dspico = on_dspico };
    sec_init(s, "setup", "Setup");
    dm_setup_check(&fs, &o, s);
    sec_finish(s);
}

static void test_dspico(void)
{
    dm_section s;
    pico_check("Pico Launcher\nLNH team", true, &s);
    CHECK_EQ(tt_find(&s, "Pico Launcher (_picoboot.nds) OK"), ST_PASS);
    CHECK_EQ(tt_find(&s, "_picoboot.nds, _pico (that is fine)"), ST_NONE);
    CHECK_EQ(tt_find(&s, "Pico Loader ARM7 missing (/_pico/picoLoader7.bin)"), ST_FAIL);
    sec_free(&s);
    pico_check("AKMenu-Next\ngithub.com/coderkei", true, &s);
    CHECK_EQ(tt_find(&s, "AKMenu-Next (_picoboot.nds) OK"), ST_PASS);
    sec_free(&s);
    pico_check("", true, &s);
    CHECK_EQ(tt_find(&s, "Pico Launcher (_picoboot.nds) OK"), ST_PASS);
    sec_free(&s);
    // nothing is found, but DS Medic was started from it
    pico_check(NULL, true, &s);
    CHECK_EQ(tt_find(&s, "No _picoboot.nds in the card's root"), ST_INFO);
    CHECK_EQ(tt_find(&s, "No _pico folder in the card's root"), ST_INFO);
    CHECK_EQ(s.n_warn + s.n_fail, 0);
    CHECK(tt_find(&s, "that is fine") < 0);
    sec_free(&s);
}

const tt_case carts_tests[] = {
    TT_CASE(test_headers), TT_CASE(test_setup), TT_CASE(test_dspico), { NULL, NULL },
};
