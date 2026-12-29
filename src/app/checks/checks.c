// DS Medic - the checks that run by themselves: firmware, battery, clock, setup
// and cartridge slots. They read the console and hand over to src/core, which
// knows what is right and what is wrong. The others have files of their own:
// check_nand.c, check_card.c, check_memory.c and check_chips.c.
// SPDX-License-Identifier: MIT
#include "app.h"
#include "lang.h"

#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

int app_build_year(void)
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

bool run_firmware(bool deep)
{
    dm_section *s = sec_begin(SEC_FIRMWARE);
    if (!A.fw)
        sec_skip(s, "Not enough memory");
    else if (!A.fw_read_ok)
    {
        sec_fail(s, "Could not read the firmware flash");
        sec_note(s, "Its chip did not answer.");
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
                sec_warn(s, "Flash reports busy while idle (status %02X)", A.hw.a7.fw_status);
            else if (A.hw.a7.fw_status & 0x02)
                sec_info(s, "Flash write latch is set (status %02X)", A.hw.a7.fw_status);
            else
                sec_pass(s, "Flash status register idle (%02X)", A.hw.a7.fw_status);
        }
    }
    sec_end(s);
    return true;
}

// ---------------------------------------------------------------------------
// power

bool run_power(bool deep)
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
    dm_power_check(&A.batt, &A.hw, &A.con, s);
    if (A.led_result == 1)
        sec_pass(s, A.con.dsi_family ? "The power LED shows its colours" : "The power LED blinks on request");
    else if (A.led_result == 2)
        sec_info(s, A.con.dsi_family ? "The power LED did not show both of its colours"
                                     : "The power LED did not blink on request");
    dm_run_report(&A.run, s);
    sec_end(s);
    return true;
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

bool run_clock(bool deep)
{
    dm_section *s = sec_begin(SEC_CLOCK);
    A.rtc_done = false; // the result of an earlier check goes now, also when this one is stopped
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
        sec_end(s);
        return false;
    }
    int64_t net = 0;
    if (A.net_unix)
        net = A.net_unix + (int64_t)((A.rtc_b.t_us - A.net_unix_at_us) / 1000000);
    dm_rtc_check(&A.rtc_a, &A.rtc_b, net, app_build_year(), s);
    A.rtc_done = true;
    sec_end(s);
    return true;
}

// ---------------------------------------------------------------------------
// setup check

bool run_setup(bool deep)
{
    dm_section *s = sec_begin(SEC_SETUP);
    bool dsi = A.con.dsi_family && !A.con.is_3ds;
    if (!plat_root()[0])
    {
        if (A.fc.present && !A.fc.patched)
            dm_flashcart_check(&A.fc, NULL, dsi, app_dsi(), s); // says why there is none
        else
            sec_fail(s, "No file system available");
        sec_end(s);
        return true;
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
    o.on_dspico = !strcmp(A.fc.io, "PICO");
    sec_kv(s, ST_NONE, "Running from", "%s", plat_root_name());
    dm_flashcart_check(&A.fc, fs, dsi, app_dsi(), s);
    if (o.target == DM_TARGET_PICO)
    {
        // the files of a DSpico: on a DSpico, or on an unlisted card that has Pico Launcher
        uint32_t psz;
        bool pdir = false;
        bool dspico = o.on_dspico || (!A.fc.model && fs->stat(fs->ctx, "/_picoboot.nds", &psz, &pdir) && !pdir);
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
    return true;
}

// ---------------------------------------------------------------------------
// slots

bool run_slots(bool deep)
{
    dm_section *s = sec_begin(SEC_SLOTS);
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
                sec_warn(s, "Header checksum mismatch (%02X vs %02X)", gh.checksum_stored, gh.checksum_calc);
                sec_note(s, "Dirty contacts can cause this. Clean them and insert the cartridge again.");
            }
        }
        else
            sec_info(s, "Cartridge present but header unreadable");
    }
    sec_end(s);
    return true;
}
