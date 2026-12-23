// DS Medic - the checks that run by themselves: firmware, battery, clock,
// memory, setup and cartridge slots. They read the console and hand over to
// src/core, which knows what is right and what is wrong. The NAND and the card
// have files of their own: check_nand.c and check_card.c.
// SPDX-License-Identifier: MIT
#include "app.h"
#include "lang.h"

#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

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

void sec_again(sec_id id, void (*lines)(dm_section *s))
{
    dm_section *s = &A.sec[id];
    uint32_t ms = s->run_ms;
    sec_clear(s);
    lines(s);
    sec_finish(s);
    s->run_ms = ms;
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
