// DS Medic - automatic diagnostic modules, quick check and full report.
// SPDX-License-Identifier: MIT
#include "app.h"
#include "plain.h"

#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>

static const char *const k_sec_ids[SEC_COUNT] = {
    "nand", "firmware", "storage", "speed", "power", "clock", "memory", "touch",
    "input", "display", "audio", "camera", "wifi", "network", "setup", "slots", "extra",
};
static const char *const k_sec_titles[SEC_COUNT] = {
    "NAND Health",      "Firmware & Settings", "Storage / SD Card", "Storage Speed", "Battery & Power",
    "Clock (RTC)",      "Memory Test",         "Touch Screen",      "Buttons & Hinge", "Display",
    "Audio",            "Cameras",             "Wi-Fi Scan",        "Network",       "Setup Check",
    "Slot-1 / Slot-2",  "More Tests",
};
static const int k_sec_weights[SEC_COUNT] = { 25, 15, 12, 4, 10, 8, 10, 8, 8, 4, 4, 4, 4, 3, 6, 0, 4 };

static int build_year(void)
{
    const char *d = __DATE__; // "Dec 20 2026"
    return atoi(d + 7);
}

static uint64_t g_t0[SEC_COUNT];

dm_section *sec_begin(sec_id id)
{
    dm_section *s = &A.sec[id];
    sec_clear(s);
    g_t0[id] = dm_time_us();
    return s;
}

void sec_end(dm_section *s)
{
    sec_finish(s);
    if (s->n_pass + s->n_warn + s->n_fail > 0)
        A.result_gen++;
    ptrdiff_t id = s - A.sec;
    if (id >= 0 && id < SEC_COUNT)
        s->run_ms = (uint32_t)((dm_time_us() - g_t0[id]) / 1000);
}

// ---------------------------------------------------------------------------
// identification

void app_identify(void)
{
    for (int i = 0; i < SEC_COUNT; i++)
        sec_init(&A.sec[i], k_sec_ids[i], k_sec_titles[i], k_sec_weights[i]);
    sec_init(&A.repairs, "repairs", "Repair Mode", 0);
    plat_hwinfo(&A.hw);
    dm_dldi_info dl;
    plat_dldi(&dl);
    // in DSi mode with no card at all, the empty driver is not a flashcart's fault either
    dm_flashcart_identify(&dl, app_on_dsi_sd() || (A.hw.dsi_mode && !plat_root()[0] && !dm_dldi_patched(&dl)), &A.fc);
    A.fc.ds_only = DM_DS_ONLY;

    uint32_t size = 256 * 1024;
    if (A.hw.arm7_ok && A.hw.a7.fw_ok)
    {
        int cap = (int)(A.hw.a7.jedec & 0xFF);
        if (cap >= 0x10 && cap <= 0x14)
            size = 1u << cap;
    }
    free(A.fw);
    A.fw = malloc(size);
    A.fw_size = size;
    A.fw_read_ok = A.fw && plat_firmware_read(0, A.fw, size);
    memset(&A.fwi, 0, sizeof(A.fwi));
    if (A.fw_read_ok)
        dm_fw_parse(A.fw, size, &A.fwi);
    dm_console_identify(&A.hw, A.fw_read_ok ? &A.fwi : NULL, &A.con);
    // What only a DSi has (NAND, cameras, SD slot) is switched off in DS mode, and not in the Flashcart build:
    // run the stripped-down Basic Health Check there.
    A.basic = !app_dsi();
    // The serial number (read-only, from the NAND) tells a DSi from a DSi XL,
    // and the Wi-Fi module byte tells the board revision.
    if (app_dsi())
        app_identity();
    app_board_update();
    battery_load_log();
    A.identified = true;
}

void app_board_update(void)
{
    const char *serial = NULL;
    if (A.ident_serial[0])
        serial = A.ident_serial;
    else if (A.nand && A.nand_done && A.nand->hwinfo_ok && A.nand->serial[0])
        serial = A.nand->serial;
    dm_board_guess(&A.con, A.fw_read_ok ? &A.fwi : NULL, &A.hw, serial, &A.board);
    dm_console_refine(&A.con, &A.board);
}

// ---------------------------------------------------------------------------
// firmware

void run_firmware(void)
{
    dm_section *s = sec_begin(SEC_FIRMWARE);
    if (!A.fw_read_ok)
    {
        sec_fail(s, 60, "Could not read the firmware flash");
        sec_note(s, "The SPI flash did not answer. Settings may be lost on reboot.");
    }
    else
    {
        dm_fw_check(&A.fwi, s);
        if (A.hw.a7.fw_ok)
        {
            sec_head(s, "Flash chip");
            uint32_t j = A.hw.a7.jedec;
            sec_kv(s, ST_NONE, "JEDEC ID", "%06lX (%s)", (unsigned long)j, dm_jedec_vendor((uint8_t)(j >> 16)));
            int cap = (int)(j & 0xFF);
            if (cap >= 0x10 && cap <= 0x14)
                sec_kv(s, ST_NONE, "Capacity", "%lu KB", (unsigned long)((1ul << cap) / 1024));
            if (A.hw.a7.fw_status & 0x01)
                sec_warn(s, 5, "Flash reports busy while idle (status %02X)", A.hw.a7.fw_status);
            else if (A.hw.a7.fw_status & 0x02)
                sec_info(s, "Flash write latch is set (status %02X)", A.hw.a7.fw_status);
            else
                sec_pass(s, "Flash status register idle (%02X)", A.hw.a7.fw_status);
        }
    }
    sec_end(s);
}

// ---------------------------------------------------------------------------
// NAND

// The NAND page of System Info, from the last check.
static void nand_page(void)
{
    dm_section *info = &A.info[INFO_NAND];
    sec_clear(info);
    info_name(INFO_NAND); // titled for a report saved before System Info is opened
    dm_nand_report(A.nand, NULL, info, A.privacy);
    sec_finish(info);
}

bool run_nand(bool thorough)
{
    dm_section *h = sec_begin(SEC_NAND);
    if (!app_dsi())
    {
        sec_unscored(h);
        if (A.con.dsi_family && DM_DS_ONLY)
            sec_skip(h, "The Flashcart build does not check the NAND");
        else if (A.con.dsi_family)
        {
            sec_skip(h, "NAND access needs DSi mode");
            sec_note(h, "This console is a DSi/3DS running DS Medic in DS mode. Launch it from TWiLight Menu++ "
                        "or Unlaunch in DSi mode to check the NAND.");
        }
        else
            sec_info(h, "%s has no NAND chip to check", A.con.short_name);
        sec_end(h);
        return true;
    }
    const dm_blockdev *bd = plat_bd_nand();
    if (!bd)
    {
        sec_fail(h, 60, "The NAND (eMMC) could not be opened");
        sec_note(h, "The internal storage did not answer. This can mean a failing eMMC.");
        sec_end(h);
        return true;
    }
    if (!A.nand)
        A.nand = calloc(1, sizeof(dm_nand));
    if (!A.nand)
    {
        sec_skip(h, "Not enough memory for the NAND check");
        sec_unscored(h);
        sec_end(h);
        return true;
    }
    A.nand_done = false; // the result of an earlier check goes now, also when this one is stopped
    memset(A.nand, 0, sizeof(*A.nand));
    memset(A.nand_raw0, 0, sizeof(A.nand_raw0));
    plat_nand_raw(0, A.nand_raw0);
    dm_nand_opts o;
    memset(&o, 0, sizeof(o));
    o.verify_hashes = true;
    o.include_dsiware = thorough || A.hash_dsiware;
    o.run_chkdsk = thorough;
    o.compare_fats = true;
    o.cb = work_progress_cb;
    work_begin("NAND Health", "Reading the internal storage (read-only)...");
    bool ok = dm_nand_analyze(A.nand, bd, A.nand_raw0, &o);
    work_end();
    if (!ok)
    {
        sec_skip(h, "Cancelled");
        sec_unscored(h);
        sec_end(h);
        return false;
    }
    dm_nand_report(A.nand, h, NULL, A.privacy);
    sec_head(h, "Safety");
    sec_note(h, "DS Medic only reads the NAND. Nothing was written.");
    sec_end(h);
    A.nand_done = true;
    nand_page();
    app_board_update();
    return true;
}

// ---------------------------------------------------------------------------
// storage

// What the card is set up for: TWiLight Menu++ on the console's own SD card, or a flashcart's menu.
static dm_target card_target(void)
{
#ifdef DM_EDITION_TWL
    return DM_TARGET_TWL;
#else
    return app_on_dsi_sd() ? DM_TARGET_TWL : DM_TARGET_PICO;
#endif
}

bool run_storage(bool chkdsk)
{
    dm_section *s = sec_begin(SEC_STORAGE);
    const dm_blockdev *bd = plat_bd_card();
    if (!bd)
    {
        sec_fail(s, 40, "No SD card / flashcart storage found");
        sec_note(s, "DS Medic could not access the card it was started from.");
        sec_end(s);
        return true;
    }
    if (!A.stor)
        A.stor = calloc(1, sizeof(dm_storage));
    if (!A.stor)
    {
        sec_skip(s, "Not enough memory for the storage check");
        sec_unscored(s);
        sec_end(s);
        return true;
    }
    A.stor_done = false;
    memset(A.stor, 0, sizeof(*A.stor));
    dm_storage_opts o;
    memset(&o, 0, sizeof(o));
    o.count_free = true;
    o.compare_fats = true;
    o.chkdsk = chkdsk;
    o.cb = work_progress_cb;
    work_begin("Storage Check", plat_root_name());
    bool ok = dm_storage_analyze(A.stor, bd, &o);
    work_end();
    if (!ok)
    {
        sec_skip(s, "Cancelled");
        sec_unscored(s);
        sec_end(s);
        return false;
    }
    sec_kv(s, ST_NONE, "Device", "%s", plat_root_name());
    dm_storage_report(A.stor, s, card_target());
    if (A.hw.a7.sd_cid_ok && app_on_dsi_sd())
    {
        sec_head(s, "Card identity");
        dm_sdcard_describe(&A.hw, s, A.privacy);
    }
    if (!chkdsk)
        sec_note(s, "Tip: the Full Report (thorough) also walks every folder to find lost or cross-linked files.");
    junk_scan(s, A.stor->rc == DM_FAT_OK && A.stor->v.cluster_bytes ? A.stor->v.cluster_bytes : 32768);
    sec_end(s);
    A.stor_done = true;
    return true;
}

bool run_speed(void)
{
    dm_section *s = sec_begin(SEC_SPEED);
    if (!plat_root()[0])
    {
        sec_skip(s, "No writable storage available");
        sec_unscored(s);
        sec_end(s);
        return true;
    }
    char why[320];
    if (app_cannot(DM_NEED_WRITE, why, sizeof(why)))
    {
        sec_skip(s, "Not possible on this card");
        sec_note(s, "%s", why);
        sec_unscored(s);
        sec_end(s);
        return true;
    }
    char dir[DM_PATH_MAX], path[DM_PATH_MAX];
    snprintf(dir, sizeof(dir), "%sDSMedic", plat_root());
    mkdir(dir, 0777);
    snprintf(path, sizeof(path), "%s/speedtest.tmp", dir);
    uint32_t kb = A.hw.dsi_mode ? 4096 : 2048;
    work_begin("Storage Speed Test", "Writing, verifying and reading a temporary file...");
    dm_bench_run(path, kb, work_progress_cb, NULL, &A.bench);
    work_end();
    remove(path);
    if (A.bench.cancelled)
    {
        sec_skip(s, "Cancelled");
        sec_unscored(s);
        sec_end(s);
        return false;
    }
    sec_kv(s, ST_NONE, "Device", "%s", plat_root_name());
    dm_bench_report(&A.bench, s);
    sec_end(s);
    A.bench_done = true;
    return true;
}

// ---------------------------------------------------------------------------
// privacy mode

void app_privacy(bool on)
{
    A.privacy = on;
    A.info_built = false; // System Info is made again when it is needed
    if (A.nand_done && A.info[INFO_NAND].ran)
        nand_page();
    dm_sdcard_privacy(&A.hw, &A.sec[SEC_STORAGE], on);
    net_results_again();
}

// ---------------------------------------------------------------------------
// power

void run_power(void)
{
    dm_section *s = sec_begin(SEC_POWER);
    dm_arm7_info a7;
    if (plat_arm7(DM_CMD_PM, 0, &a7) && a7.pm_ok)
    {
        memcpy(A.hw.a7.pm, a7.pm, sizeof(a7.pm));
        A.hw.a7.pm_ok = 1;
    }
    if (A.hw.dsi_mode && plat_arm7(DM_CMD_BPTWL, 0, &a7) && a7.bptwl_ok)
    {
        memcpy(A.hw.a7.bptwl, a7.bptwl, sizeof(a7.bptwl));
        A.hw.a7.bptwl_ok = 1;
    }
    dm_battery_decode(plat_battery_raw(), A.hw.dsi_mode, &A.batt);
    if (!A.blog_loaded)
        battery_load_log();
    dm_power_check(&A.batt, &A.bh, &A.hw, &A.con, s);
    dm_battest_report(&A.btest, &A.bh, s);
    if (!A.hw.dsi_mode && plat_arm7(DM_CMD_TEMP, 0, &a7) && a7.tsc_ok)
    {
        int32_t t10 = (int32_t)((int64_t)a7.tsc_temp * 10 / 4096); // from 20.12 fixed point
        char t[16];
        dm_fmt_tenths(t, sizeof(t), t10, false);
        if (t10 > -200 && t10 < 900)
            sec_kv(s, t10 >= 550 ? ST_WARN : ST_NONE, "Temperature", "%s " G_DEGREE "C (touch controller sensor)", t);
    }
    if (A.led_result == 1)
        sec_pass(s, "Power LED blinks on request");
    else if (A.led_result == 2)
        sec_info(s, "Power LED did not blink on request (not every model lets software blink it)");

    sec_end(s);
}

// ---------------------------------------------------------------------------
// clock

static bool rtc_sample_cmd(int cmd, dm_rtc_sample *o)
{
    dm_arm7_info a7;
    memset(o, 0, sizeof(*o));
    if (!plat_arm7(cmd, 0, &a7))
        return false;
    o->ok = a7.rtc_ok;
    o->stat1 = a7.rtc_stat1;
    o->stat2 = a7.rtc_stat2;
    memcpy(o->dt, a7.rtc_dt, 7);
    o->t_us = dm_time_us();
    return true;
}

bool app_rtc_sample(dm_rtc_sample *o)
{
    return rtc_sample_cmd(DM_CMD_RTC, o);
}

bool app_rtc_time(dm_rtc_sample *o)
{
    return rtc_sample_cmd(DM_CMD_RTC_TIME, o);
}

bool run_clock(void)
{
    dm_section *s = sec_begin(SEC_CLOCK);
    work_begin("Clock (RTC)", "Checking that the real-time clock is ticking...");
    app_rtc_sample(&A.rtc_a);
    uint64_t t0 = dm_time_us();
    bool ok = true;
    while (dm_time_us() - t0 < 2300000)
    {
        int pct = (int)((dm_time_us() - t0) * 100 / 2300000);
        if (!work_tick(pct, NULL))
        {
            ok = false;
            break;
        }
    }
    app_rtc_sample(&A.rtc_b);
    work_end();
    if (!ok)
    {
        sec_skip(s, "Cancelled");
        sec_unscored(s);
        sec_end(s);
        return false;
    }
    int64_t net = 0;
    if (A.net_unix)
        net = A.net_unix + (int64_t)((A.rtc_b.t_us - A.net_unix_at_us) / 1000000);
    dm_rtc_check(&A.rtc_a, &A.rtc_b, net, build_year(), s);
    A.rtc_done = true;
    sec_end(s);
    return true;
}

// ---------------------------------------------------------------------------
// memory

bool run_memory(bool thorough)
{
    dm_section *s = sec_begin(SEC_MEMORY);
    uint32_t free_b = plat_heap_free();
    uint32_t reserve = 512 * 1024;
    uint32_t want = thorough ? (free_b > reserve ? free_b - reserve : 0) : 1024 * 1024;
    if (want > free_b)
        want = free_b / 2;
    want &= ~0xFFFFu;
    void *blk = NULL;
    while (want >= 64 * 1024 && !(blk = aligned_alloc(32, want)))
        want -= 64 * 1024;
    bool cancelled = false;
    work_begin("Memory Test", "Testing main RAM...");
    if (blk)
    {
        volatile uint32_t *p = plat_uncached(blk, want);
        dm_memtest_result r;
        bool ok = dm_memtest_run(p, want, DM_MT_ALL, NULL, work_progress_cb, NULL, &r);
        if (!ok && r.cancelled)
            cancelled = true;
        else
        {
            A.mem_main = r; // "Last RAM test" in System Info: a finished one
            A.mem_done = true;
            char label[48];
            snprintf(label, sizeof(label), "Main RAM (%lu KB tested)", (unsigned long)(want / 1024));
            dm_memtest_report(&r, s, label);
        }
        free(blk);
    }
    else
        sec_skip(s, "Could not reserve RAM for the test");
    // VRAM banks that are not showing the screens
    for (int i = 0; i < plat_vram_count() && !cancelled; i++)
    {
        uint32_t bytes = 0;
        volatile uint32_t *p = plat_vram_map(i, &bytes);
        if (!p)
            continue;
        char what[48];
        snprintf(what, sizeof(what), "Testing %s...", plat_vram_name(i));
        work_tick(-1, what);
        dm_memtest_result r;
        bool ok = dm_memtest_run(p, bytes, DM_MT_ALL & ~DM_MT_BYTES, NULL, work_progress_cb, NULL, &r);
        plat_vram_unmap(i);
        if (!ok && r.cancelled)
        {
            cancelled = true;
            break;
        }
        dm_memtest_report(&r, s, plat_vram_name(i));
    }
    work_end();
    if (cancelled)
    {
        sec_clear(s);
        sec_skip(s, "Cancelled");
        sec_unscored(s);
        sec_end(s);
        return false;
    }
    sec_kv(s, ST_NONE, "Total RAM", "%d MB (%s)", A.con.ram_mb, A.hw.dsi_mode ? "DSi mode" : "DS mode");
    if (!thorough)
        sec_note(s, "Quick test of 1 MB. All Tests > Memory does the full test.");
    sec_end(s);
    return true;
}

// ---------------------------------------------------------------------------
// setup check (stdio based file access)

typedef struct
{
    char base[DM_PATH_MAX];
    DIR *dir;
    char dir_path[DM_PATH_MAX];
    int dir_idx;
} vfs_ctx;

static void vfs_path(vfs_ctx *c, const char *p, char *out, size_t len)
{
    // base is "sd:" or "fat:" on the console; p starts with '/'
    snprintf(out, len, "%s%s", c->base, p);
}

static bool vfs_stat(void *ctx, const char *path, uint32_t *size, bool *is_dir)
{
    char full[DM_PATH_MAX];
    vfs_path(ctx, path, full, sizeof(full));
    struct stat st;
    if (stat(full, &st) != 0)
        return false;
    *size = (uint32_t)st.st_size;
    *is_dir = S_ISDIR(st.st_mode);
    return true;
}

static int32_t vfs_read(void *ctx, const char *path, uint32_t off, void *buf, uint32_t len)
{
    char full[DM_PATH_MAX];
    vfs_path(ctx, path, full, sizeof(full));
    FILE *f = fopen(full, "rb");
    if (!f)
        return -1;
    int32_t n = -1;
    if (fseek(f, (long)off, SEEK_SET) == 0)
        n = (int32_t)fread(buf, 1, len, f);
    fclose(f);
    return n;
}

static bool vfs_list(void *ctx, const char *dir, int idx, char *name, size_t namelen, uint32_t *size, bool *is_dir)
{
    vfs_ctx *c = ctx;
    char full[DM_PATH_MAX];
    vfs_path(c, dir, full, sizeof(full));
    if (!c->dir || strcmp(full, c->dir_path) != 0 || idx != c->dir_idx)
    {
        if (c->dir)
            closedir(c->dir);
        c->dir = opendir(full);
        dm_strlcpy(c->dir_path, full, sizeof(c->dir_path));
        c->dir_idx = 0;
        if (!c->dir)
            return false;
        // skip to idx
        for (int i = 0; i < idx; i++)
        {
            struct dirent *e;
            do
                e = readdir(c->dir);
            while (e && (strcmp(e->d_name, ".") == 0 || strcmp(e->d_name, "..") == 0));
            if (!e)
                return false;
            c->dir_idx++;
        }
    }
    struct dirent *e;
    do
        e = readdir(c->dir);
    while (e && (strcmp(e->d_name, ".") == 0 || strcmp(e->d_name, "..") == 0));
    if (!e)
        return false;
    c->dir_idx++;
    dm_strlcpy(name, e->d_name, namelen);
    char fp[DM_PATH_MAX + 64];
    snprintf(fp, sizeof(fp), "%s%s%s", full, full[strlen(full) - 1] == '/' ? "" : "/", e->d_name);
    struct stat st;
    if (stat(fp, &st) == 0)
    {
        *size = (uint32_t)st.st_size;
        *is_dir = S_ISDIR(st.st_mode);
    }
    else
    {
        *size = 0;
        *is_dir = false;
    }
    return true;
}

void run_setup(void)
{
    dm_section *s = sec_begin(SEC_SETUP);
    bool dsi = A.con.dsi_family && !A.con.is_3ds;
    if (!plat_root()[0])
    {
        if (A.fc.present && !A.fc.patched)
            dm_flashcart_check(&A.fc, NULL, dsi, app_dsi(), s); // says why there is none
        else
            sec_fail(s, 40, "No file system available");
        sec_end(s);
        return;
    }
    static vfs_ctx c;
    memset(&c, 0, sizeof(c));
    dm_strlcpy(c.base, plat_root(), sizeof(c.base));
    size_t bl = strlen(c.base);
    if (bl && c.base[bl - 1] == '/')
        c.base[bl - 1] = 0;
    dm_vfs fs = { vfs_stat, vfs_read, vfs_list, &c };
    dm_setup_opts o;
    memset(&o, 0, sizeof(o));
    o.target = card_target();
    o.dsi_mode = A.hw.dsi_mode;
    o.dsi_family = A.con.dsi_family;
    o.is_3ds = A.con.is_3ds;
    o.nand_known = A.nand_done;
    o.unlaunch_installed = A.nand_done && A.nand->unl.installed;
    o.dldi_name = A.hw.dldi_present ? A.hw.dldi_name : NULL;
    sec_kv(s, ST_NONE, "Running from", "%s", plat_root_name());
    dm_flashcart_check(&A.fc, &fs, dsi, app_dsi(), s);
    if (o.target == DM_TARGET_PICO)
    {
        // the files of a DSpico: on a DSpico, or on an unlisted card that has Pico Launcher
        uint32_t psz;
        bool pdir = false;
        bool dspico = !strcmp(A.fc.io, "PICO") || (!A.fc.model && vfs_stat(&c, "/_picoboot.nds", &psz, &pdir) && !pdir);
        if (dspico && !DM_DS_ONLY)
            dm_setup_check(&fs, &o, s);
        else if (A.fc.model && !DM_DS_ONLY)
            sec_info(s, "The Flashcart build of DS Medic is the one for this card");
        dm_twlm_on_flashcart(&fs, s);
    }
    else
        dm_setup_check(&fs, &o, s);
    if (c.dir)
        closedir(c.dir);
    sec_end(s);
}

// ---------------------------------------------------------------------------
// slots

void run_slots(void)
{
    dm_section *s = sec_begin(SEC_SLOTS);
    sec_unscored(s);
    sec_head(s, "Slot-1 (DS game card slot)");
    uint16_t mc;
    bool inserted;
    if (plat_slot1_status(&mc, &inserted))
    {
        static const char *pw[] = { "off", "powering on", "on", "powering off" };
        sec_kv(s, ST_NONE, "Card", "%s", inserted ? "inserted" : "empty");
        sec_kv(s, ST_NONE, "Power", "%s (SCFG_MC %04X)", pw[(mc >> 2) & 3], mc);
    }
    else
    {
        if (A.fc.present && !A.fc.slot2)
            sec_kv(s, ST_NONE, "Card", "in use by your %s (running from it)", A.fc.name);
        else
            sec_kv(s, ST_NONE, "Card", "not inspected in DS mode");
    }
    dm_dldi_info d;
    plat_dldi(&d);
    if (dm_dldi_patched(&d))
    {
        sec_head(s, "DLDI driver");
        dm_dldi_describe(&d, s);
    }
    sec_head(s, "Slot-2 (GBA slot)");
    if (A.con.dsi_family)
        sec_kv(s, ST_NONE, "Slot-2", "not present on DSi/3DS");
    else if (A.fc.present && A.fc.slot2)
    {
        char why[320];
        app_cannot(DM_NEED_SLOT2, why, sizeof(why));
        sec_info(s, "GBA slot test: not possible with this card");
        sec_note(s, "%s", why);
    }
    else if (!plat_slot2_present())
        sec_info(s, "No GBA cartridge detected");
    else
    {
        uint8_t h[0xC0];
        dm_gba_header gh;
        if (plat_slot2_read(0, h, sizeof(h)) && dm_gba_header_parse(h, &gh))
        {
            sec_kv(s, ST_NONE, "Title", "%s", gh.title);
            sec_kv(s, ST_NONE, "Game code", "%s, maker %s, v%u", gh.gamecode, gh.maker, gh.version);
            if (gh.checksum_ok)
                sec_pass(s, "Header checksum OK (%02X): slot-2 contacts read cleanly", gh.checksum_stored);
            else
            {
                sec_warn(s, 0, "Header checksum mismatch (%02X vs %02X)", gh.checksum_stored, gh.checksum_calc);
                sec_note(s, "Dirty or worn cartridge/slot contacts give read errors. Clean and re-insert.");
            }
        }
        else
            sec_info(s, "Cartridge present but header unreadable");
    }
    sec_end(s);
}

// ---------------------------------------------------------------------------
// results list after a multi-module run

// The worst line of a check (a failure before a warning), or NULL.
static const dm_line *worst_line(const dm_section *s)
{
    const dm_line *w = NULL;
    for (int i = 0; i < s->nlines; i++)
    {
        const dm_line *l = &s->lines[i];
        if (l->status == ST_FAIL)
            return l;
        if (l->status == ST_WARN && !w)
            w = l;
    }
    return w;
}

// One plain line about a check's problem: the fixes list's tip title when
// there is one, else the result line made short.
static void problem_words(int sec, char *out, size_t len)
{
    const dm_line *l = worst_line(&A.sec[sec]);
    if (!l)
    {
        out[0] = 0;
        return;
    }
    char text[128];
    const char *sep = strchr(l->text, '\x01'); // "key\x01value" lines
    if (sep)
        snprintf(text, sizeof(text), "%.*s: %s", (int)(sep - l->text), l->text, sep + 1);
    else
        dm_strlcpy(text, l->text, sizeof(text));
    const dm_fix *f = fixes_for(sec, (dm_status)l->status, text);
    if (f && f->title[0])
        dm_plain_line(f->title, 36, out, len);
    else
        dm_plain_line(text, 36, out, len);
}

// The list of checks on the bottom screen, in both views.
#define RES_Y0 21
typedef struct
{
    int row_h, rows;        // height of a row, rows on screen
    int first;              // the check at the top
    uint8_t len[SEC_COUNT]; // rows of each check: 2 with its problem below (plain view)
    bool bar;               // a scroll bar is shown
} res_list;

// Moves the list so that check sel is on screen, without empty rows at the end.
static void res_scroll(res_list *l, int n, int sel)
{
    l->first = DM_MIN(l->first, sel);
    int used = 0;
    for (int i = sel; i >= l->first; i--)
    {
        used += l->len[i];
        if (used > l->rows)
        {
            l->first = i + 1;
            break;
        }
    }
    used = 0;
    for (int i = l->first; i < n; i++)
        used += l->len[i];
    while (l->first > 0 && used + l->len[l->first - 1] <= l->rows)
        used += l->len[--l->first];
}

// Where check i is on screen: its first row and how many rows of it fit. 0 = not on screen.
static int res_rows(const res_list *l, int i, int *row)
{
    if (i < l->first)
        return 0;
    *row = 0;
    for (int k = l->first; k < i; k++)
        *row += l->len[k];
    return DM_CLAMP(l->rows - *row, 0, l->len[i]);
}

static bool res_scrollbar(const res_list *l, int n)
{
    int total = 0, above = 0;
    for (int i = 0; i < n; i++)
    {
        total += l->len[i];
        if (i < l->first)
            above += l->len[i];
    }
    if (total <= l->rows)
        return false;
    int track = l->rows * l->row_h;
    int h = DM_MAX(track * l->rows / total, 8);
    int y = RES_Y0 + (track - h) * DM_MIN(above, total - l->rows) / (total - l->rows);
    ui_rect(SCR_BOT, SCR_W - 5, RES_Y0, 3, track, C_PANEL2);
    ui_rect(SCR_BOT, SCR_W - 5, y, 3, h, C_ACC_D);
    return true;
}

// The simple view: a sentence for the console and a word for each check.
static void draw_plain(const int *ids, int n, int sel, res_list *l)
{
    int fails = 0, warns = 0;
    for (int i = 0; i < n; i++)
    {
        const dm_section *s = &A.sec[ids[i]];
        if (s->ran && s->status == ST_FAIL)
            fails++;
        else if (s->ran && s->status == ST_WARN)
            warns++;
    }
    int f2 = 0;
    int overall = app_overall(&f2);
    top_header();
    top_identity(58);
    char v[96];
    dm_plain_verdict(A.con.short_name, fails, warns, A.quick_stopped, v, sizeof(v));
    ui_round_rect(SCR_TOP, 10, 92, SCR_W - 20, 62, C_PANEL);
    uint16_t vc = fails ? C_FAIL : warns ? C_WARN : A.quick_stopped ? C_INFO : C_PASS;
    char lines[3][64];
    int nl = ui_wrap(v, 30, lines, 3);
    for (int i = 0; i < nl; i++)
        ui_text_center(SCR_TOP, &font_bold, SCR_W / 2, 100 + i * 15 + (nl == 1 ? 8 : 0), vc, lines[i]);
    if (overall >= 0)
    {
        char sc[40];
        snprintf(sc, sizeof(sc), "Health score %d of 100", overall);
        ui_text_center(SCR_TOP, &font_small, SCR_W / 2, 140, C_DIM, sc);
    }
    int fixes, tips;
    repair_counts(&fixes, &tips);
    if (fixes || tips)
    {
        char b[56];
        snprintf(b, sizeof(b), "X: Repair Mode (%d fix%s, %d tip%s)", fixes, fixes == 1 ? "" : "es", tips,
                 tips == 1 ? "" : "s");
        ui_text_center(SCR_TOP, &font_small, SCR_W / 2, 166, C_ACC_L, b);
    }

    char words[SEC_COUNT][48]; // the problem of each check that has one
    l->row_h = 12;
    l->rows = 13;
    for (int i = 0; i < n; i++)
    {
        const dm_section *s = &A.sec[ids[i]];
        words[i][0] = 0;
        if (s->ran && (s->status == ST_WARN || s->status == ST_FAIL))
            problem_words(ids[i], words[i], sizeof(words[i]));
        l->len[i] = words[i][0] ? 2 : 1;
    }
    res_scroll(l, n, sel);

    ui_clear(SCR_BOT, C_BG);
    char pos[16];
    snprintf(pos, sizeof(pos), "%d/%d", sel + 1, n);
    bot_title("In plain words", pos);
    for (int i = l->first; i < n; i++)
    {
        const dm_section *s = &A.sec[ids[i]];
        int row, fit = res_rows(l, i, &row);
        if (!fit)
            break;
        int y = RES_Y0 + row * l->row_h;
        if (i == sel)
            ui_round_rect(SCR_BOT, 2, y, SCR_W - 10, fit * l->row_h, C_SEL);
        ui_text(SCR_BOT, &font_small, 8, y + 1, i == sel ? C_WHITE : C_TEXT, dm_plain_name(s->id, s->title));
        dm_status st = s->ran && !s->skipped ? (dm_status)s->status : ST_SKIP;
        uint16_t c = st == ST_PASS ? C_PASS : st == ST_WARN ? C_WARN : st == ST_FAIL ? C_FAIL : st == ST_INFO ? C_INFO
                                                                                                      : C_DIM;
        char w[24];
        snprintf(w, sizeof(w), "%s %s", ui_status_glyph(st), dm_plain_word(st));
        ui_text_right(SCR_BOT, &font_small, SCR_W - 12, y + 1, c, w);
        if (fit > 1)
        {
            char t[56];
            snprintf(t, sizeof(t), G_RIGHT " %s", words[i]);
            ui_text(SCR_BOT, &font_small, 16, y + 13, i == sel ? C_TEXT : C_DIM, t);
        }
    }
    l->bar = res_scrollbar(l, n);
    bot_footer("A:open B:back X:repair Y:list START:save");
    plat_snapshot("results simple");
}

// The detailed view: the score of the console and of each check.
static void draw_scores(const int *ids, int n, int sel, const char *title, res_list *l)
{
    int fails = 0;
    int overall = app_overall(&fails);
    top_header();
    top_identity(58);
    draw_score_panel(SCR_TOP, 16, 92, 224, overall,
                     A.quick_stopped ? "HEALTH SO FAR" : A.basic ? "BASIC HEALTH SCORE" : "OVERALL HEALTH");
    ui_text_center(SCR_TOP, &font_small, SCR_W / 2, 150, C_DIM,
                   A.quick_stopped ? "Stopped early: not every check was done"
                   : overall >= 0  ? dm_verdict_hint(overall)
                                   : "No scored results yet");
    char b[48];
    if (fails)
    {
        snprintf(b, sizeof(b), "%d failed check%s found", fails, fails == 1 ? "" : "s");
        ui_text_center(SCR_TOP, &font_small, SCR_W / 2, 164, C_FAIL, b);
    }
    int fixes, tips;
    repair_counts(&fixes, &tips);
    if (fixes)
    {
        snprintf(b, sizeof(b), "X: Repair Mode (%d possible fix%s)", fixes, fixes == 1 ? "" : "es");
        ui_text_center(SCR_TOP, &font_small, SCR_W / 2, 178, C_ACC_L, b);
    }

    l->row_h = 15;
    l->rows = 10;
    memset(l->len, 1, sizeof(l->len));
    res_scroll(l, n, sel);
    ui_clear(SCR_BOT, C_BG);
    snprintf(b, sizeof(b), "%d/%d", sel + 1, n);
    bot_title(title, b);
    for (int i = l->first; i < n && i < l->first + l->rows; i++)
    {
        const dm_section *s = &A.sec[ids[i]];
        int y = RES_Y0 + (i - l->first) * l->row_h;
        if (i == sel)
            ui_round_rect(SCR_BOT, 2, y, SCR_W - 10, l->row_h - 1, C_SEL);
        ui_text(SCR_BOT, &font_small, 8, y + 2, i == sel ? C_WHITE : C_TEXT, s->title);
        char tag[16];
        sec_short_status(s, tag, sizeof(tag));
        if (s->ran && s->scored && s->score >= 0)
            ui_text_right(SCR_BOT, &font_bold, SCR_W - 44, y, ui_score_color(s->score), tag);
        if (s->ran)
            ui_status_tag(SCR_BOT, SCR_W - 38, y + 2, s->status);
    }
    l->bar = res_scrollbar(l, n);
    bot_footer("A:open B:back X:repair Y:plain START:save");
    plat_snapshot("results");
}

// "Run again" on the page of a result. From the list of a health check, a check
// goes as deep as it went for that list; on its own, as All Tests runs it.
static bool g_listed, g_listed_deep;

static bool again_deep(bool alone)
{
    return g_listed ? g_listed_deep : alone;
}
static void rr_nand(int i)
{
    (void)i;
    run_nand(again_deep(A.thorough));
}
static void rr_storage(int i)
{
    (void)i;
    run_storage(again_deep(A.thorough));
}
static void rr_memory(int i)
{
    (void)i;
    run_memory(again_deep(true));
}
static void rr_speed(int i)
{
    (void)i;
    run_speed();
}
static void rr_firmware(int i)
{
    (void)i;
    run_firmware();
}
static void rr_power(int i)
{
    (void)i;
    run_power();
}
static void rr_clock(int i)
{
    (void)i;
    run_clock();
}
static void rr_setup(int i)
{
    (void)i;
    run_setup();
}
static void rr_slots(int i)
{
    (void)i;
    run_slots();
}

void view_check(int sec)
{
    static void (*const k_again[SEC_COUNT])(int) = {
        [SEC_NAND] = rr_nand,       [SEC_STORAGE] = rr_storage, [SEC_MEMORY] = rr_memory,
        [SEC_SPEED] = rr_speed,     [SEC_FIRMWARE] = rr_firmware, [SEC_POWER] = rr_power,
        [SEC_CLOCK] = rr_clock,     [SEC_SETUP] = rr_setup,     [SEC_SLOTS] = rr_slots,
    };
    view_section(&A.sec[sec], k_again[sec]);
}

void results_screen(const int *ids, int n, const char *title, bool deep)
{
    int sel = 0;
    bool redraw = true;
    bool plain = A.set.simple;
    res_list l;
    memset(&l, 0, sizeof(l));
    wait_release();
    for (;;)
    {
        if (redraw)
        {
            if (plain)
                draw_plain(ids, n, sel, &l);
            else
                draw_scores(ids, n, sel, title, &l);
            redraw = false;
        }
        top_refresh();
        plat_frame();
        const plat_input *in = plat_in();
        int old = sel;
        bool open = in->down & K_A;
        if (in->repeat & K_DOWN)
            sel = (sel + 1) % n;
        if (in->repeat & K_UP)
            sel = (sel + n - 1) % n;
        if (in->repeat & K_RIGHT)
            sel = DM_MIN(sel + 10, n - 1);
        if (in->repeat & K_LEFT)
            sel = DM_MAX(sel - 10, 0);
        if (l.bar && hit(SCR_W - 8, RES_Y0, 8, l.rows * l.row_h))
            sel = (in->py - RES_Y0) * n / (l.rows * l.row_h); // the scroll bar
        else
            for (int i = l.first; i < n; i++)
            {
                int row, fit = res_rows(&l, i, &row);
                if (!fit)
                    break;
                if (hit(0, RES_Y0 + row * l.row_h, SCR_W, fit * l.row_h))
                {
                    open |= sel == i;
                    sel = i;
                    break;
                }
            }
        if (in->down & K_Y)
        {
            // the choice is kept on the card for the next results
            plain = !plain;
            A.set.simple = plain;
            app_settings_save();
            redraw = true;
        }
        if (sel != old)
            redraw = true;
        if (open)
        {
            g_listed = true;
            g_listed_deep = deep;
            view_check(ids[sel]);
            g_listed = false;
            redraw = true;
            continue;
        }
        if (in->down & K_START)
        {
            write_report(true);
            redraw = true;
        }
        if (in->down & K_X)
        {
            repair_mode();
            redraw = true;
        }
        if (in->down & K_B)
            break;
    }
    wait_release();
}

// ---------------------------------------------------------------------------
// quick check / full report

int quick_check_run(int *ids)
{
    int n = 0;
    A.quick_stopped = true; // until all are done. The one that was stopped is listed, as cancelled
    run_firmware();
    ids[n++] = SEC_FIRMWARE;
    run_power();
    ids[n++] = SEC_POWER;
    ids[n++] = SEC_CLOCK;
    if (!run_clock())
        return n;
    ids[n++] = SEC_MEMORY;
    if (!run_memory(false))
        return n;
    ids[n++] = SEC_STORAGE;
    if (!run_storage(false))
        return n;
    if (app_dsi())
    {
        ids[n++] = SEC_NAND;
        if (!run_nand(false))
            return n;
    }
    run_setup();
    ids[n++] = SEC_SETUP;
    run_slots();
    ids[n++] = SEC_SLOTS;
    A.quick_stopped = false;
    return n;
}

void quick_check(void)
{
    int ids[SEC_COUNT];
    int n = quick_check_run(ids);
    if (!A.quick_stopped)
        history_add(A.basic ? "Basic" : "Quick");
    repair_offer(); // problems that can be repaired: offer Repair Mode first
    results_screen(ids, n, A.basic ? "Basic Health Check" : "Quick Health Check", false);
}

void full_report(void)
{
    char why[320];
    if (app_cannot(DM_NEED_WRITE, why, sizeof(why)))
    {
        msg_box("Report not saved", why); // the report is a file: say so before the checks run
        return;
    }
    bool thorough = ask_yes_no("Generate Full Report",
                               "Run the thorough checks too?\n\nThorough mode walks every folder on the SD card and "
                               "verifies every installed title. It can take several minutes on a full card.",
                               "Thorough", "Normal");
    A.quick_stopped = false; // a stopped Full Report shows no results
    run_firmware();
    run_power();
    if (!run_clock())
        return;
    if (!run_memory(thorough))
        return;
    if (!run_storage(thorough))
        return;
    if (app_dsi() && !run_nand(thorough))
        return;
    run_setup();
    run_slots();
    build_sysinfo();
    history_add("Full");
    if (write_report(true))
    {
        int ids[SEC_COUNT];
        int n = 0;
        for (int i = 0; i < SEC_COUNT; i++)
            if (A.sec[i].ran)
                ids[n++] = i;
        repair_offer();
        results_screen(ids, n, "Full Report", thorough);
    }
}

// ---------------------------------------------------------------------------
// report file

static bool file_exists(const char *p)
{
    struct stat st;
    return stat(p, &st) == 0;
}

bool write_report(bool interactive)
{
    if (!plat_root()[0])
    {
        if (interactive)
            msg_box("Report", "No writable storage was found, so the report cannot be saved.");
        return false;
    }
    char why[320];
    if (app_cannot(DM_NEED_WRITE, why, sizeof(why)))
    {
        if (interactive)
            msg_box("Report not saved", why);
        return false;
    }
    if (!A.info_built)
        build_sysinfo();
    char dir[DM_PATH_MAX], path[DM_PATH_MAX];
    snprintf(dir, sizeof(dir), "%sDSMedic", plat_root());
    mkdir(dir, 0777);
    snprintf(path, sizeof(path), "%s/DSMedic_Report.txt", dir);
    if (file_exists(path) && interactive)
    {
        int c = ask_choice3("Report already exists",
                            "A previous DSMedic_Report.txt was found on the card. What should DS Medic do?",
                            "Overwrite it", "Keep it, save new file alongside", "Cancel");
        if (c < 0)
            return false;
        if (c == 1)
        {
            for (int i = 2; i < 100; i++)
            {
                snprintf(path, sizeof(path), "%s/DSMedic_Report_%d.txt", dir, i);
                if (!file_exists(path))
                    break;
            }
        }
    }
    dm_section *list[SEC_COUNT + INFO_COUNT + 1];
    int n = 0;
    for (int i = 0; i < SEC_COUNT; i++)
        if (A.sec[i].ran)
            list[n++] = &A.sec[i];
    if (A.repairs.ran && A.repairs.nlines)
        list[n++] = &A.repairs;
    for (int i = 0; i < INFO_COUNT; i++)
        if (A.info[i].ran && A.info[i].nlines)
            list[n++] = &A.info[i];
    char when[40] = "unknown (clock not readable)";
    dm_rtc_sample now;
    if (app_rtc_sample(&now) && now.ok)
    {
        dm_datetime dt;
        if (dm_rtc_to_datetime(&now, &dt))
            snprintf(when, sizeof(when), "%04d-%02d-%02d %02d:%02d", dt.year, dt.mon, dt.day, dt.hour, dt.min);
    }
    char model[64];
    snprintf(model, sizeof(model), "%s%s%s", A.con.name, A.con.emulator[0] ? " / emulator: " : "", A.con.emulator);
    dm_report_meta m;
    memset(&m, 0, sizeof(m));
    m.edition = DM_EDITION_NAME;
    m.console = model;
    m.mode = A.hw.dsi_mode ? "DSi mode" : (A.basic ? "DS mode (Basic Health Check)" : "DS mode");
    m.datetime = when;
    m.boot = A.hw.argv0[0] ? A.hw.argv0 : "unknown";
    m.privacy = A.privacy;
    m.cached = false;
    FILE *f = fopen(path, "wb");
    bool ok = f && dm_report_write(f, &m, list, n);
    if (f && fclose(f) != 0)
        ok = false;
    if (ok)
    {
        dm_strlcpy(A.report_path, path, sizeof(A.report_path));
        A.report_written = true;
    }
    if (interactive)
    {
        char msg[DM_PATH_MAX + 160];
        if (ok)
            snprintf(msg, sizeof(msg),
                     "Report saved to:\n%s\n\nPost this file when asking for help on forums or Reddit.%s", path,
                     A.privacy ? "\n(Serial numbers and network names are masked.)" : "");
        else
            snprintf(msg, sizeof(msg), "Could not write the report to\n%s", path);
        msg_box(ok ? "Report saved" : "Report failed", msg);
    }
    return ok;
}
