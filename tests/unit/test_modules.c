// DS Medic - tests for storage, power, clock, memtest, touch, carts/setup,
// network and the report writer.
// SPDX-License-Identifier: MIT
#include <stdlib.h>
#include <unistd.h>

#include "carts.h"
#include "clock.h"
#include "dm_fat.h"
#include "hash.h"
#include "memtest.h"
#include "net.h"
#include "power.h"
#include "reportfile.h"
#include "storage.h"
#include "touch.h"
#include "tt.h"

// ---------------------------------------------------------------- storage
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
    CHECK_EQ(tt_find(&s, "3 unreadable sector(s), first at 12345"), ST_FAIL);
    sec_free(&s);
    tt_img_close(&img);
    uint32_t st = 1, st2 = 1;
    uint8_t p1[100], p2[100];
    dm_pattern_fill(p1, 100, &st);
    dm_pattern_fill(p2, 100, &st2);
    CHECK(memcmp(p1, p2, 100) == 0);
}

// ---------------------------------------------------------------- power
static void test_battery(void)
{
    dm_battery b;
    dm_battery_decode(0x8F, true, &b);
    CHECK_EQ(b.level, 15);
    CHECK(b.charging);
    CHECK_EQ(b.bars, 4);
    dm_battery_decode(0x07, true, &b);
    CHECK_EQ(b.bars, 2);
    dm_battery_decode(0x01, true, &b);
    CHECK_EQ(b.bars, 0);
    dm_battery_decode(0x03, false, &b);
    CHECK(b.ds_style);
    CHECK_EQ(b.bars, 1);

    char text[8192], line[64];
    size_t pos = 0;
    dm_battlog_format_header(text, sizeof(text), "DSi", 3, true);
    pos = strlen(text);
    // 5h40 from full to low (level 3): nominal DSi level 3 = 390 min -> 85% = 331
    for (uint32_t t = 0; t <= 400 * 60; t += 60)
    {
        uint8_t lv = t < 120 * 60 ? 15 : t < 240 * 60 ? 11 : t < 340 * 60 ? 7 : 3;
        dm_battlog_format_sample(line, sizeof(line), t, lv, false);
        pos += (size_t)snprintf(text + pos, sizeof(text) - pos, "%s", line);
        if (lv == 3)
            break;
    }
    dm_battlog *log = (dm_battlog *)malloc(sizeof(dm_battlog));
    CHECK(dm_battlog_parse(text, log));
    CHECK_STR(log->model, "DSi");
    CHECK_EQ(log->backlight, 3);
    CHECK(log->dsi_mode);
    dm_batt_health h;
    dm_battlog_analyze(log, &h);
    CHECK(h.have_result);
    CHECK(h.complete);
    CHECK_EQ(h.runtime_min, 340);
    CHECK_EQ(h.nominal_min, 390);
    CHECK_EQ(h.health_pct, 102);

    // power loss after 3h on a DS Lite at brightness level 5 (390 min nominal)
    dm_battlog_format_header(text, sizeof(text), "DS Lite", 5, false);
    pos = strlen(text);
    for (uint32_t t = 0; t <= 180 * 60; t += 60)
    {
        dm_battlog_format_sample(line, sizeof(line), t, 15, false);
        pos += (size_t)snprintf(text + pos, sizeof(text) - pos, "%s", line);
    }
    CHECK(dm_battlog_parse(text, log));
    dm_battlog_analyze(log, &h);
    CHECK(h.have_result);
    CHECK_EQ(h.runtime_min, 180);
    CHECK_EQ(h.health_pct, 46);
    dm_section s;
    dm_hwinfo hw;
    memset(&hw, 0, sizeof(hw));
    dm_console c;
    memset(&c, 0, sizeof(c));
    c.model = DM_MODEL_DS_LITE;
    dm_battery_decode(0x0F, false, &b);
    sec_init(&s, "pw", "Battery", 10);
    dm_power_check(&b, &h, &hw, &c, &s);
    sec_finish(&s);
    CHECK_EQ(tt_find(&s, "Battery is worn out (~46% of new)"), ST_FAIL);
    sec_free(&s);
    // user stopped the test early -> no result
    strcat(text, "# end\n");
    CHECK(dm_battlog_parse(text, log));
    dm_battlog_analyze(log, &h);
    CHECK(!h.have_result);
    sec_init(&s, "pw", "Battery", 10);
    dm_power_check(&b, &h, &hw, &c, &s);
    sec_finish(&s);
    CHECK_EQ(tt_find(&s, "No runtime test yet"), ST_INFO);
    CHECK_EQ(s.score, 100);
    sec_free(&s);
    free(log);
}

// ---------------------------------------------------------------- clock
static void test_clock(void)
{
    CHECK_EQ(dm_unix_from_civil(1970, 1, 1, 0, 0, 0), 0);
    CHECK_EQ(dm_unix_from_civil(2000, 1, 1, 0, 0, 0), 946684800LL);
    CHECK_EQ(dm_unix_from_civil(2026, 12, 20, 14, 30, 5), 1797777005LL);
    CHECK_EQ(dm_weekday_from_civil(2026, 12, 20), 0); // Sunday
    CHECK_EQ(dm_weekday_from_civil(2000, 1, 1), 6);   // Saturday

    dm_rtc_sample a = { .ok = true, .stat1 = 0x02, .dt = { 0x26, 0x12, 0x20, 0x00, 0x14, 0x30, 0x05 }, .t_us = 1000000 };
    dm_rtc_sample b = a;
    b.dt[6] = 0x07;
    b.t_us = 3050000;
    dm_section s;
    sec_init(&s, "rtc", "Clock", 10);
    dm_rtc_check(&a, &b, 0, 2026, &s);
    sec_finish(&s);
    CHECK_EQ(s.score, 100);
    CHECK_EQ(tt_find(&s, "RTC is ticking (2s in 2050 ms)"), ST_PASS);
    sec_free(&s);

    // stopped clock + POC flag
    b = a;
    b.t_us = 3000000;
    a.stat1 |= 0x80;
    sec_init(&s, "rtc", "Clock", 10);
    dm_rtc_check(&a, &b, 0, 2026, &s);
    sec_finish(&s);
    CHECK_EQ(tt_find(&s, "RTC is not counting"), ST_FAIL);
    CHECK_EQ(tt_find(&s, "Power-loss flag set"), ST_WARN);
    sec_free(&s);

    // invalid BCD, reset date, internet comparison
    dm_rtc_sample bad = { .ok = true, .stat1 = 2, .dt = { 0x26, 0x13, 0x45, 0, 0x25, 0x61, 0 } };
    sec_init(&s, "rtc", "Clock", 10);
    dm_rtc_check(&bad, NULL, 0, 2026, &s);
    sec_finish(&s);
    CHECK_EQ(tt_find(&s, "invalid date/time"), ST_FAIL);
    sec_free(&s);
    dm_rtc_sample reset = { .ok = true, .stat1 = 2, .dt = { 0x00, 0x01, 0x01, 6, 0x00, 0x01, 0 } };
    sec_init(&s, "rtc", "Clock", 10);
    dm_rtc_check(&reset, NULL, 0, 2026, &s);
    sec_finish(&s);
    CHECK_EQ(tt_find(&s, "reset value"), ST_WARN);
    sec_free(&s);
    a.stat1 = 2;
    sec_init(&s, "rtc", "Clock", 10);
    dm_rtc_check(&a, NULL, 1797777005LL + 3600 * 5, 2026, &s); // console 5h behind UTC
    sec_finish(&s);
    CHECK_EQ(tt_find(&s, "Differs from UTC by 5h00 (time zone)"), ST_INFO);
    sec_free(&s);
    // 12-hour mode with PM flag
    dm_rtc_sample pm = { .ok = true, .stat1 = 0, .dt = { 0x26, 0x12, 0x20, 0, 0x40 | 0x02, 0x00, 0 } };
    dm_datetime d;
    CHECK(dm_rtc_to_datetime(&pm, &d));
    CHECK_EQ(d.hour, 14);
    dm_rtc_sample feb = { .ok = true, .stat1 = 2, .dt = { 0x25, 0x02, 0x29, 0, 0, 0, 0 } };
    CHECK(!dm_rtc_to_datetime(&feb, &d));
    dm_rtc_sample off = { .ok = false };
    sec_init(&s, "rtc", "Clock", 10);
    dm_rtc_check(&off, NULL, 0, 2026, &s);
    sec_finish(&s);
    CHECK_EQ(s.status, ST_FAIL);
    sec_free(&s);
}

// ---------------------------------------------------------------- memtest
typedef struct
{
    uint32_t stuck_mask;  // bits stuck at 1 at one address
    uint32_t stuck_index;
    uint32_t alias_bit;   // address line shorted: index ^ alias_bit hits the same cell
    volatile uint32_t *base;
} fault;

static void f_wr(void *ctx, volatile uint32_t *p, uint32_t v)
{
    fault *f = (fault *)ctx;
    uint32_t i = (uint32_t)(p - f->base);
    if (f->alias_bit)
        i &= ~f->alias_bit;
    f->base[i] = v;
}

static uint32_t f_rd(void *ctx, volatile uint32_t *p)
{
    fault *f = (fault *)ctx;
    uint32_t i = (uint32_t)(p - f->base);
    if (f->alias_bit)
        i &= ~f->alias_bit;
    uint32_t v = f->base[i];
    if (f->stuck_mask && i == f->stuck_index)
        v |= f->stuck_mask;
    return v;
}

static void test_memtest(void)
{
    uint32_t words = 64 * 1024;
    uint32_t *buf = (uint32_t *)malloc(words * 4);
    dm_memtest_result r;
    CHECK(dm_memtest_run(buf, words * 4, DM_MT_ALL, NULL, NULL, NULL, &r));
    CHECK_EQ(r.errors, 0);
    CHECK_EQ(r.tests_run, 6);

    fault f = { .stuck_mask = 0x00010000, .stuck_index = 777, .base = buf };
    dm_mem_ops ops = { f_wr, f_rd, &f };
    CHECK(dm_memtest_run(buf, words * 4, DM_MT_ALL, &ops, NULL, NULL, &r));
    CHECK(r.errors > 0);
    CHECK_EQ(r.stuck_high, 0x00010000);
    CHECK_EQ(r.first_bad, (uintptr_t)(buf + 777));
    dm_section s;
    sec_init(&s, "mem", "Memory", 10);
    dm_memtest_report(&r, &s, "Main RAM");
    sec_finish(&s);
    CHECK_EQ(s.status, ST_FAIL);
    CHECK(tt_find(&s, "Bits flipped to 1: 00010000") >= 0);
    sec_free(&s);

    fault g = { .alias_bit = 1u << 12, .base = buf };
    dm_mem_ops ops2 = { f_wr, f_rd, &g };
    CHECK(dm_memtest_run(buf, words * 4, DM_MT_ADDRBUS, &ops2, NULL, NULL, &r));
    CHECK(r.errors > 0);
    CHECK_STR(r.failed_test, "address bus");
    free(buf);
}

// ---------------------------------------------------------------- touch
static void test_touch(void)
{
    dm_touch_targets t;
    dm_touch_targets_init(&t);
    CHECK_EQ(t.tx[0], 24);
    CHECK_EQ(t.ty[8], 167);
    dm_tpoint pts[10];
    for (int i = 0; i < 9; i++)
    {
        for (int k = 0; k < 10; k++)
        {
            // +2 px x error everywhere, +5 px y error on target 4 only
            pts[k].x = (int16_t)(t.tx[i] + 2);
            pts[k].y = (int16_t)(t.ty[i] + (i == 4 ? 5 : 0));
            pts[k].rawx = (uint16_t)(0x2DF + (t.tx[i] + 2 - 32) * 2652 / 192);
            pts[k].rawy = (uint16_t)(0x32C + (t.ty[i] - 32) * 2491 / 128);
        }
        dm_touch_targets_set(&t, i, pts, 10);
    }
    dm_user_settings us;
    memset(&us, 0, sizeof(us));
    us.cal_adc_x1 = 0x02DF, us.cal_adc_y1 = 0x032C, us.cal_px1 = 0x20, us.cal_py1 = 0x20;
    us.cal_adc_x2 = 0x0D3B, us.cal_adc_y2 = 0x0CE7, us.cal_px2 = 0xE0, us.cal_py2 = 0xA0;
    dm_touch_acc a;
    dm_touch_accuracy(&t, &us, &a);
    CHECK_EQ(a.measured, 9);
    CHECK_EQ(a.worst, 4);
    CHECK_EQ(a.max_err10, 53); // sqrt(2^2 + 5^2) = 5.38
    CHECK(a.fit_ok);
    CHECK(a.scale_x1000 > 13000 && a.scale_x1000 < 14500);
    CHECK(a.cal_err10 <= 60);

    // jitter: points alternate +-1 px around (100,100) -> sd 1.00
    dm_tpoint j[100];
    for (int i = 0; i < 100; i++)
    {
        j[i].x = (int16_t)(100 + ((i & 1) ? 1 : -1));
        j[i].y = 100;
    }
    dm_touch_jitter jit;
    dm_touch_jitter_eval(j, 100, 0, &jit);
    CHECK_EQ(jit.sd_x100, 100);
    CHECK_EQ(jit.sd_y100, 0);
    CHECK_EQ(jit.range_x, 2);

    // horizontal line y = 96 with one spike of 10 px and a gap of 60 px
    dm_tpoint l[200];
    int n = 0;
    for (int x = 10; x < 246; x += 2)
    {
        if (x > 120 && x < 180)
            continue;
        l[n].x = (int16_t)x;
        l[n].y = (int16_t)(96 + (x == 60 ? 10 : 0));
        n++;
    }
    dm_touch_line line;
    dm_touch_line_eval(l, n, true, &line);
    CHECK(line.max_dev >= 9 && line.max_dev <= 10);
    CHECK(line.max_gap >= 58);
    CHECK(line.length >= 230);

    dm_touch_grid g;
    memset(&g, 0, sizeof(g));
    for (int y = 0; y < 192; y += 4)
        for (int x = 0; x < 256; x += 4)
            if (!(x >= 128 && x < 144 && y >= 96 && y < 112))
                dm_touch_grid_add(&g, x, y);
    CHECK_EQ(dm_touch_grid_count(&g), DM_GRID_W * DM_GRID_H - 1);
    CHECK_EQ(dm_touch_grid_dead(&g), 1);

    dm_touch_results res;
    memset(&res, 0, sizeof(res));
    res.have_acc = true;
    res.acc = a;
    res.have_jitter = true;
    res.jit = jit;
    res.have_hline = true;
    res.hline = line;
    res.have_grid = true;
    res.grid = g;
    dm_section s;
    sec_init(&s, "touch", "Touch", 10);
    dm_touch_report(&res, &us, &s);
    sec_finish(&s);
    CHECK_EQ(tt_find(&s, "Touch is a little off"), -1);
    CHECK_EQ(tt_find(&s, "Touch accuracy is good"), ST_PASS);
    CHECK_EQ(tt_find(&s, "never registered"), ST_WARN);
    CHECK_EQ(tt_find(&s, "px gap"), ST_WARN);
    sec_free(&s);

    dm_touch_pressure p;
    for (int i = 0; i < 10; i++)
    {
        pts[i].z1 = (uint16_t)(100 + i * 20);
        pts[i].z2 = (uint16_t)(900 - i * 30);
    }
    dm_touch_pressure_eval(pts, 10, &p);
    CHECK(p.responsive);
    CHECK_EQ(p.z1_min, 100);
    CHECK_EQ(p.z2_min, 630);
}

// ---------------------------------------------------------------- carts + setup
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
    dm_vfs fs = { v_stat, v_read, v_list, &ctx };

    dm_section s;
    dm_setup_opts o = { .target = DM_TARGET_PICO, .dldi_name = "DSpico" };
    sec_init(&s, "setup", "Setup", 10);
    dm_setup_check(&fs, &o, &s);
    sec_finish(&s);
    CHECK_EQ(tt_find(&s, "Pico Launcher (_picoboot.nds) OK"), ST_PASS);
    CHECK_EQ(tt_find(&s, "Pico Loader ARM7 present"), ST_PASS);
    CHECK(tt_find(&s, "biosnds7.rom") >= 0);
    CHECK_EQ(s.score, 100);
    sec_free(&s);

    dm_setup_opts t = { .target = DM_TARGET_TWL, .nand_known = true, .unlaunch_installed = true, .dsi_mode = true };
    sec_init(&s, "setup", "Setup", 10);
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
    sec_init(&s, "setup", "Setup", 10);
    dm_setup_check(&fs, &lite, &s);
    sec_finish(&s);
    CHECK_EQ(tt_find(&s, "BOOT.NDS (TWiLight launcher) OK"), ST_PASS);
    CHECK_EQ(tt_find(&s, "No NAND on this console: nothing to back up"), ST_INFO);
    CHECK(tt_find(&s, "No NAND backup found") < 0);
    CHECK(tt_find(&s, "Unlaunch") < 0);
    CHECK_EQ(s.score, 100);
    sec_free(&s);

    // a DSi running TWiLight in DS mode still gets the NAND advice
    dm_setup_opts dsmode = { .target = DM_TARGET_TWL, .dsi_family = true };
    sec_init(&s, "setup", "Setup", 10);
    dm_setup_check(&fs, &dsmode, &s);
    sec_finish(&s);
    CHECK_EQ(tt_find(&s, "BOOT.NDS (Unlaunch target) OK"), ST_PASS);
    CHECK_EQ(tt_find(&s, "No NAND backup found"), ST_WARN);
    sec_free(&s);

    // 3DS: the DSi NAND backup advice does not apply
    dm_setup_opts n3ds = { .target = DM_TARGET_TWL, .dsi_family = true, .is_3ds = true, .dsi_mode = true };
    sec_init(&s, "setup", "Setup", 10);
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
        dm_vfs fs2 = { v_stat, v_read, v_list, &c2 };
        sec_init(&s, "setup", "Setup", 10);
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

// ---------------------------------------------------------------- network
static void test_net(void)
{
    CHECK_EQ(dm_http_parse_date("Sun, 20 Dec 2026 14:30:05 GMT"), 1797777005LL);
    CHECK_EQ(dm_http_parse_date("garbage"), 0);
    const char *resp = "HTTP/1.1 200 OK\r\nContent-Type: text/plain\r\ndate: Sun, 20 Dec 2026 14:30:05 GMT\r\n\r\nbody";
    CHECK_EQ(dm_http_status(resp), 200);
    char v[64];
    CHECK(dm_http_header(resp, "Date", v, sizeof(v)) > 0);
    CHECK_STR(v, "Sun, 20 Dec 2026 14:30:05 GMT");
    CHECK_EQ(dm_http_header(resp, "X-Missing", v, sizeof(v)), -1);

    dm_net_result r;
    memset(&r, 0, sizeof(r));
    r.wifi_hw_ok = r.attempted = true;
    CHECK_EQ(dm_net_verdict(&r), DM_NET_NONE);
    r.associated = r.dhcp_ok = true;
    r.ntcp = 2;
    r.tcp[0].name = "Google DNS";
    r.tcp[1].name = "Cloudflare";
    CHECK_EQ(dm_net_verdict(&r), DM_NET_LOCAL);
    r.dns_ok = true;
    r.tcp[0].ok = true;
    r.tcp[0].ms = 35;
    CHECK_EQ(dm_net_verdict(&r), DM_NET_PARTIAL);
    r.tcp[1].ok = true;
    r.tcp[1].ms = 50;
    r.http_ok = true;
    r.http_status = 200;
    strcpy(r.http_host, "example.com");
    CHECK_EQ(dm_net_verdict(&r), DM_NET_FULL);
    dm_section s;
    sec_init(&s, "net", "Network", 10);
    dm_net_report(&r, &s, true);
    sec_finish(&s);
    CHECK_EQ(tt_find(&s, "Internet: FULL"), ST_PASS);
    CHECK_EQ(tt_find(&s, "Latency"), ST_PASS);
    CHECK(tt_find(&s, "(hidden)") >= 0);
    CHECK_EQ(s.score, 100);
    sec_free(&s);

    // joined the access point, but DHCP never answered; signal not measured
    dm_net_result d;
    memset(&d, 0, sizeof(d));
    d.wifi_hw_ok = d.attempted = d.associated = true;
    d.assoc_ms = 1234;
    d.ap_signal_pct = -1;
    strcpy(d.ap_ssid, "HomeNet");
    strcpy(d.error, "DHCP timed out");
    sec_init(&s, "net", "Network", 10);
    dm_net_report(&d, &s, true);
    sec_finish(&s);
    CHECK_EQ(tt_find(&s, "Connected to access point in 1234 ms"), ST_PASS);
    CHECK_EQ(tt_find(&s, "No IP address (DHCP failed)"), ST_FAIL);
    CHECK(tt_find(&s, "DHCP timed out") >= 0);
    CHECK(tt_find(&s, "Signal") < 0);
    CHECK(tt_find(&s, "HomeNet") < 0); // privacy
    sec_free(&s);
    sec_init(&s, "net", "Network", 10);
    dm_net_report(&d, &s, false);
    sec_finish(&s);
    CHECK_EQ(tt_find(&s, "Connected to HomeNet in 1234 ms"), ST_PASS);
    sec_free(&s);

    dm_scan sc;
    memset(&sc, 0, sizeof(sc));
    sc.dsi_mode = false;
    sc.n = 3;
    strcpy(sc.ap[0].ssid, "WPAnet");
    sc.ap[0].channel = 1;
    sc.ap[0].rssi = 80;
    sc.ap[0].security = DM_SEC_WPA2;
    strcpy(sc.ap[1].ssid, "Neighbour");
    sc.ap[1].channel = 2;
    sc.ap[1].rssi = 40;
    sc.ap[1].security = DM_SEC_WPA2;
    strcpy(sc.ap[2].ssid, "Open");
    sc.ap[2].channel = 6;
    sc.ap[2].rssi = 30;
    sc.ap[2].security = DM_SEC_OPEN;
    sc.ap[2].compatible = true;
    CHECK_EQ(dm_best_channel(&sc), 11);
    sec_init(&s, "wifi", "Wi-Fi", 10);
    dm_wifi_scan_report(&sc, &s, false);
    sec_finish(&s);
    CHECK_EQ(tt_find(&s, "Wi-Fi radio works: 3 network(s) found"), ST_PASS);
    CHECK(tt_find(&s, "11.........") < 0);
    CHECK(tt_find(&s, "11...1.......") >= 0);
    sec_free(&s);
    sc.n = 0;
    sec_init(&s, "wifi", "Wi-Fi", 10);
    dm_wifi_scan_report(&sc, &s, false);
    sec_finish(&s);
    CHECK_EQ(tt_find(&s, "No access points found"), ST_WARN);
    sec_free(&s);
    dm_ap ap = { .rssi = -65 };
    CHECK_EQ(dm_signal_percent(&ap, true), 50);
}

// ---------------------------------------------------------------- report
static void test_report_file(void)
{
    dm_section a, b, c;
    sec_init(&a, "nand", "NAND Health", 30);
    sec_pass(&a, "Partition table matches the DSi layout");
    sec_kv(&a, ST_NONE, "Free", "120.5 MB");
    sec_bar(&a, ST_NONE, 40, "Used");
    sec_note(&a, "a note");
    sec_finish(&a);
    sec_init(&b, "rtc", "Clock", 10);
    sec_warn(&b, 10, "Clock is at its reset value (2000-01-01) and this line is deliberately long enough to wrap "
                     "around the 78 column limit of the report file");
    sec_finish(&b);
    sec_init(&c, "net", "Network", 10); // not run
    dm_section *secs[3] = { &a, &b, &c };
    int fails;
    CHECK_EQ(dm_overall_score(secs, 3, &fails), 98);
    char *buf = NULL;
    size_t len = 0;
    FILE *f = open_memstream(&buf, &len);
    dm_report_meta m = { .edition = "TWiLight Menu++ Edition", .console = "Nintendo DSi", .mode = "DSi mode",
                         .datetime = "2026-12-20 14:30", .privacy = true };
    CHECK(dm_report_write(f, &m, secs, 3));
    fclose(f);
    CHECK(strstr(buf, "DS Medic Diagnostic Report v" DM_VERSION_STR) != NULL);
    CHECK(strstr(buf, "OVERALL HEALTH: 98/100 - EXCELLENT") != NULL);
    CHECK(strstr(buf, "[PASS] Partition table matches") != NULL);
    CHECK(strstr(buf, "Free .............. 120.5 MB") != NULL);
    CHECK(strstr(buf, "[########............]  40% Used") != NULL);
    CHECK(strstr(buf, "Network ....................... not run") != NULL);
    CHECK(strstr(buf, "END OF DS MEDIC DIAGNOSTIC REPORT") != NULL);
    // no line longer than 78 characters
    int maxlen = 0, cur = 0;
    for (char *p = buf; *p; p++)
    {
        if (*p == '\n')
        {
            maxlen = DM_MAX(maxlen, cur);
            cur = 0;
        }
        else
            cur++;
    }
    CHECK(maxlen <= 78);
    free(buf);
    sec_free(&a);
    sec_free(&b);
    sec_free(&c);
}

const tt_case module_tests[] = {
    TT_CASE(test_storage), TT_CASE(test_bench_and_scan), TT_CASE(test_battery), TT_CASE(test_clock),
    TT_CASE(test_memtest), TT_CASE(test_touch),          TT_CASE(test_headers), TT_CASE(test_setup),
    TT_CASE(test_net),     TT_CASE(test_report_file),    { NULL, NULL },
};
