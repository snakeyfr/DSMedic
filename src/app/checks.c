// DS Medic - the checks that run by themselves.
// SPDX-License-Identifier: MIT
#include "app.h"
#include "plain.h"
#include "lang.h"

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

    uint8_t hdr[0x40] = { 0 };
    plat_firmware_read(0, hdr, sizeof(hdr));
    uint32_t size = dm_fw_read_size(A.hw.arm7_ok && A.hw.a7.fw_ok ? A.hw.a7.jedec : 0, hdr);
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
            unsigned kb;
            const char *chip = dm_fw_chip(A.hw.a7.jedec, &kb);
            sec_kv(s, ST_NONE, "JEDEC ID", "%06lX (%s)", (unsigned long)A.hw.a7.jedec, chip);
            if (kb && kb < 128)
                sec_kv(s, ST_NONE, "Capacity", "%u KB (newer DSi and 3DS consoles)", kb);
            else if (kb)
                sec_kv(s, ST_NONE, "Capacity", "%u KB", kb);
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
    o.include_dsiware = thorough;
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

// The card's section, from what the last check and the fake card test found.
static void storage_lines(dm_section *s)
{
    sec_kv(s, ST_NONE, "Device", "%s", plat_root_name());
    dm_storage_report(A.stor, s, card_target());
    dm_capacity_report(&A.capacity, s);
    if (A.hw.a7.sd_cid_ok && app_on_dsi_sd())
    {
        sec_head(s, "Card identity");
        dm_sdcard_describe(&A.hw, s, A.privacy);
    }
    if (!A.stor->chk_ran)
        sec_note(s, "Tip: the Full Report (thorough) also walks every folder to find lost or cross-linked files.");
    junk_scan(s, A.stor->rc == DM_FAT_OK && A.stor->v.cluster_bytes ? A.stor->v.cluster_bytes : 32768);
}

void storage_again(void)
{
    if (!A.stor_done)
    {
        run_storage(false);
        return;
    }
    dm_section *s = sec_begin(SEC_STORAGE);
    storage_lines(s);
    sec_end(s);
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
    storage_lines(s);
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
        sec_pass(s, A.con.dsi_family ? "The power LED shows its colours" : "The power LED blinks on request");
    else if (A.led_result == 2)
        sec_info(s, A.con.dsi_family ? "The power LED did not show both of its colours"
                                     : "The power LED did not blink on request");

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
            phrase(label, sizeof(label), "Main RAM (%lu KB tested)", (unsigned long)(want / 1024));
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
        phrase(what, sizeof(what), "Testing %s...", plat_vram_name(i));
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
        sec_note(s, "Quick test of 1 MB. All Tests > System has the full test.");
    sec_end(s);
    return true;
}

// ---------------------------------------------------------------------------
// setup check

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
    const dm_vfs *fs = card_files();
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
    dm_flashcart_check(&A.fc, fs, dsi, app_dsi(), s);
    if (o.target == DM_TARGET_PICO)
    {
        // the files of a DSpico: on a DSpico, or on an unlisted card that has Pico Launcher
        uint32_t psz;
        bool pdir = false;
        bool dspico = !strcmp(A.fc.io, "PICO") || (!A.fc.model && fs->stat(fs->ctx, "/_picoboot.nds", &psz, &pdir) && !pdir);
        if (dspico && !DM_DS_ONLY)
            dm_setup_check(fs, &o, s);
        else if (A.fc.model && !DM_DS_ONLY)
            sec_info(s, "The Flashcart build of DS Medic is the one for this card");
        dm_twlm_on_flashcart(fs, s);
    }
    else
        dm_setup_check(fs, &o, s);
    card_files_close();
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
        dm_gamecard_report(&A.gamecard, s);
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
