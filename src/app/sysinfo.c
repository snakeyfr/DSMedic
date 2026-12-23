// DS Medic - System Info: every piece of console information we can read,
// split into pages (L/R to switch).
// SPDX-License-Identifier: MIT
#include "app.h"

#include <stdio.h>
#include <string.h>

static const char *const k_info_ids[INFO_COUNT] = { "i_console", "i_cpu",  "i_fw",    "i_wifi", "i_power", "i_clock",
                                                    "i_storage", "i_nand", "i_slots", "i_regs", "i_soft" };
static const char *const k_info_titles[INFO_COUNT] = {
    "Console", "CPU & Memory", "Firmware & User", "Wi-Fi", "Power", "Clock", "Storage", "NAND", "Slots", "Registers",
    "Software",
};

void info_name(int page)
{
    dm_section *s = &A.info[page];
    dm_strlcpy(s->id, k_info_ids[page], sizeof(s->id));
    dm_strlcpy(s->title, k_info_titles[page], sizeof(s->title));
    sec_unscored(s);
}

static void sec_copy_lines(dm_section *dst, const dm_section *src)
{
    for (int i = 0; i < src->nlines; i++)
    {
        const dm_line *l = &src->lines[i];
        if (l->kind == LN_KV)
        {
            const char *val = l->text + l->keylen;
            if (*val == ':')
                val++;
            while (*val == ' ')
                val++;
            char key[64];
            int n = l->keylen < 63 ? l->keylen : 63;
            memcpy(key, l->text, (size_t)n);
            key[n] = 0;
            sec_kv(dst, (dm_status)l->status, key, "%s", val);
        }
        else
            sec_add(dst, (dm_status)l->status, (dm_linekind)l->kind, "%s", l->text);
    }
}

static const char *onoff(bool b)
{
    return b ? "yes" : "no";
}

static void page_console(dm_section *s)
{
    app_board_update();
    sec_head(s, "Model and motherboard");
    dm_board_describe(&A.board, s);
    sec_head(s, "Hardware");
    dm_console_describe(&A.hw, &A.con, s, A.privacy);
    sec_head(s, "Model details");
    sec_kv(s, ST_NONE, "Family", "%s", A.con.dsi_family ? "DSi / 3DS" : "DS / DS Lite");
    sec_kv(s, ST_NONE, "Unit type", "%s", A.con.dev_unit ? "development / debug" : "retail");
    sec_kv(s, ST_NONE, "Cameras", "%s", onoff(A.con.has_cameras));
    sec_kv(s, ST_NONE, "WPA/WPA2 Wi-Fi", "%s", onoff(A.con.has_wpa));
    sec_kv(s, ST_NONE, "Backlight", "%d level%s", A.con.backlight_levels, A.con.backlight_levels == 1 ? "" : "s");
    sec_kv(s, ST_NONE, "Battery gauge", "%s", A.con.battery_levels ? "levels (DSi)" : "high/low only");
    if (A.fw_read_ok)
        sec_kv(s, ST_NONE, "FW console byte", "%02X (%s)", A.fwi.console_type,
               dm_fw_console_type_name(A.fwi.console_type));
    if (app_dsi())
    {
        // read once from the NAND (serial, region, System Menu version)
        app_identity();
        sec_kv(s, ST_NONE, "System version", "%s", A.ident_sysver[0] ? A.ident_sysver : "unknown");
        if (A.ident_region >= 0)
            sec_kv(s, ST_NONE, "Region", "%s", dm_region_name(A.ident_region));
        if (A.ident_serial[0] && A.privacy)
        {
            char masked[16];
            snprintf(masked, sizeof(masked), "%.2s**********", A.ident_serial);
            sec_kv(s, ST_NONE, "Serial", "%s (masked)", masked);
        }
        else if (A.ident_serial[0])
            sec_kv(s, ST_NONE, "Serial", "%s", A.ident_serial);
        else
            sec_note(s, "The serial number could not be read from the NAND.");
    }
    if (A.con.emulator[0])
        sec_kv(s, ST_INFO, "Emulator", "%s", A.con.emulator);
}

static void page_cpu(dm_section *s)
{
    plat_regs r;
    plat_regs_read(&r);
    sec_head(s, "Processors");
    sec_kv(s, ST_NONE, "ARM9", "ARM946E-S @ %d MHz", A.con.cpu_mhz ? A.con.cpu_mhz : 67);
    if (r.cp15_id)
    {
        sec_kv(s, ST_NONE, "CP15 main ID", "%08lX (rev %lu)", (unsigned long)r.cp15_id,
               (unsigned long)(r.cp15_id & 0xF));
        uint32_t ct = r.cp15_cache;
        unsigned dsize = (ct >> 18) & 0xF, isize = (ct >> 6) & 0xF;
        sec_kv(s, ST_NONE, "Caches", "I %u KB, D %u KB (type %08lX)", isize ? (1u << (isize - 1)) : 0,
               dsize ? (1u << (dsize - 1)) : 0, (unsigned long)ct);
        // The CP15 TCM regions are mapping windows (libnds maps the 32 KB
        // ITCM over 32 MB); the memories themselves are 32 KB and 16 KB.
        for (int t = 0; t < 2; t++)
        {
            uint32_t reg = t ? r.dtcm_reg : r.itcm_reg;
            uint64_t win = (uint64_t)512 << ((reg >> 1) & 0x1F);
            sec_kv(s, ST_NONE, t ? "DTCM" : "ITCM", "%s, window %lu %s @ %08lX", t ? "16 KB" : "32 KB",
                   (unsigned long)(win >= (1u << 20) ? win >> 20 : win >> 10), win >= (1u << 20) ? "MB" : "KB",
                   (unsigned long)(reg & ~0xFFFu));
        }
        sec_kv(s, ST_NONE, "CP15 control", "%08lX (MPU %s, D-cache %s, I-cache %s)", (unsigned long)r.cp15_ctrl,
               (r.cp15_ctrl & 1) ? "on" : "off", (r.cp15_ctrl & 4) ? "on" : "off",
               (r.cp15_ctrl & 0x1000) ? "on" : "off");
    }
    sec_kv(s, ST_NONE, "ARM7", "ARM7TDMI @ 33 MHz");
    if (A.hw.dsi_mode)
        sec_kv(s, ST_NONE, "DSP", "Teak (XpertTeak) @ 134 MHz");
    sec_head(s, "Memory");
    sec_kv(s, ST_NONE, "Main RAM", "%d MB", A.con.ram_mb);
    sec_kv(s, ST_NONE, "Heap", "%lu KB total, %lu KB free", (unsigned long)(A.hw.heap_total / 1024),
           (unsigned long)(plat_heap_free() / 1024));
    sec_kv(s, ST_NONE, "VRAM", "656 KB in 9 banks");
    sec_kv(s, ST_NONE, "Shared WRAM", "32 KB (WRAMCNT %u)", r.wramcnt & 3);
    sec_kv(s, ST_NONE, "ARM7 WRAM", "64 KB");
    if (A.hw.dsi_mode)
        sec_kv(s, ST_NONE, "DSi NWRAM", "768 KB (3 x 256 KB)");
    sec_kv(s, ST_NONE, "Stack pointer", "%08lX", (unsigned long)r.sp);
    if (A.mem_done)
        sec_kv(s, A.mem_main.errors ? ST_FAIL : ST_PASS, "Last RAM test", "%lu KB, %lu error(s)",
               (unsigned long)(A.mem_main.bytes / 1024), (unsigned long)A.mem_main.errors);
    sec_head(s, "Runtime");
    uint32_t up = (uint32_t)((dm_time_us() - A.boot_us) / 1000000);
    sec_kv(s, ST_NONE, "Uptime", "%lu:%02lu:%02lu", (unsigned long)(up / 3600), (unsigned long)((up / 60) % 60),
           (unsigned long)(up % 60));
    sec_kv(s, ST_NONE, "Frames (ARM9)", "%lu", (unsigned long)plat_frames());
    dm_arm7_info a7;
    if (plat_arm7(DM_CMD_PM, 0, &a7))
        sec_kv(s, ST_NONE, "Frames (ARM7)", "%lu, FIFO errors %lu", (unsigned long)a7.arm7_frames,
               (unsigned long)a7.fifo_errors);
    else
        sec_kv(s, ST_WARN, "ARM7 link", "no reply");
}

static void page_power(dm_section *s)
{
    dm_battery b;
    dm_battery_decode(plat_battery_raw(), A.hw.dsi_mode, &b);
    sec_kv(s, ST_NONE, "Battery raw", "%02X", b.raw);
    if (b.ds_style)
        sec_kv(s, ST_NONE, "Battery", "%s", b.level >= 8 ? "OK (high)" : "LOW");
    else
        sec_kv(s, ST_NONE, "Battery", "level %u/15, %d of 4 bars, ~%d%%", b.level, b.bars, b.percent_approx);
    sec_kv(s, ST_NONE, "Charger", "%s", b.charging ? "connected" : "not connected");
    dm_pm_describe(&A.hw, &A.con, s);
    if (A.hw.dsi_mode)
    {
        sec_head(s, "Power controller (BPTWL)");
        dm_bptwl_describe(&A.hw, s);
    }
    dm_arm7_info a7;
    if (!A.hw.dsi_mode && plat_arm7(DM_CMD_TEMP, 0, &a7) && a7.tsc_ok)
    {
        char t[16];
        dm_fmt_tenths(t, sizeof(t), (int32_t)((int64_t)a7.tsc_temp * 10 / 4096), false);
        sec_kv(s, ST_NONE, "Temperature", "%s " G_DEGREE "C (TSC raw %u/%u)", t, a7.tsc_temp1, a7.tsc_temp2);
    }
    if (A.bh.have_result)
        sec_kv(s, ST_NONE, "Battery health", "~%d%% (%lu of %lu min)", A.bh.health_pct, (unsigned long)A.bh.runtime_min,
               (unsigned long)A.bh.nominal_min);
}

static void page_clock(dm_section *s)
{
    dm_arm7_info a7;
    dm_hwinfo tmp = A.hw;
    if (plat_arm7(DM_CMD_RTC, 0, &a7))
    {
        tmp.a7.rtc_ok = a7.rtc_ok;
        tmp.a7.rtc_stat1 = a7.rtc_stat1;
        tmp.a7.rtc_stat2 = a7.rtc_stat2;
        memcpy(tmp.a7.rtc_dt, a7.rtc_dt, 7);
        memcpy(tmp.a7.rtc_alarm1, a7.rtc_alarm1, 3);
        memcpy(tmp.a7.rtc_alarm2, a7.rtc_alarm2, 3);
        tmp.a7.rtc_adjust = a7.rtc_adjust;
        tmp.a7.rtc_free = a7.rtc_free;
    }
    dm_rtc_describe(&tmp, s);
    int64_t now = plat_unix_time();
    if (now > 0)
        sec_kv(s, ST_NONE, "System time", "%lld (unix)", (long long)now);
    if (A.fw_read_ok)
    {
        sec_kv(s, ST_NONE, "Alarm (settings)", "%02u:%02u %s", A.fwi.us.alarm_hour, A.fwi.us.alarm_min,
               (A.fwi.us.alarm_flags & 1) ? "on" : "off");
        sec_kv(s, ST_NONE, "RTC offset", "%ld", (long)A.fwi.us.rtc_offset);
    }
    if (A.net_unix)
        sec_kv(s, ST_NONE, "Internet time", "%lld (from HTTP Date)", (long long)A.net_unix);
}

static void page_storage(dm_section *s)
{
    sec_kv(s, ST_NONE, "Root", "%s", plat_root()[0] ? plat_root() : "none");
    sec_kv(s, ST_NONE, "Device", "%s", plat_root_name());
    dm_dldi_info d;
    plat_dldi(&d);
    if (A.fc.present || dm_dldi_patched(&d))
    {
        sec_head(s, "DLDI driver");
        if (A.fc.present)
            sec_kv(s, ST_NONE, "Flashcart", "%s%s", A.fc.name, A.fc.model ? "" : " (not in DS Medic's list)");
        else
            sec_kv(s, ST_NONE, "Flashcart", "not used (DS Medic runs from the SD card)");
        dm_dldi_describe(&d, s);
    }
    if (A.hw.a7.sd_cid_ok)
    {
        sec_head(s, "DSi SD slot card");
        dm_sdcard_describe(&A.hw, s, A.privacy);
        if (A.hw.a7.sd_sectors)
        {
            char sz[24];
            dm_fmt_size(sz, sizeof(sz), (uint64_t)A.hw.a7.sd_sectors * 512);
            sec_kv(s, ST_NONE, "SD capacity", "%s (%lu sectors)", sz, (unsigned long)A.hw.a7.sd_sectors);
        }
    }
    if (A.stor_done)
    {
        sec_head(s, "File system");
        dm_storage_describe(A.stor, s);
    }
    else
        sec_note(s, "Run Storage / SD Card for partition and file system details.");
    if (A.bench_done && A.bench.ok)
        sec_kv(s, ST_NONE, "Speed", "read %lu KB/s, write %lu KB/s", (unsigned long)A.bench.read_kbs,
               (unsigned long)A.bench.write_kbs);
}

static void page_nand(dm_section *s)
{
    if (!app_dsi())
    {
        sec_kv(s, ST_NONE, "NAND", "%s",
               !A.con.dsi_family ? "none (DS/DS Lite)" : DM_DS_ONLY ? "not in the Flashcart build" : "needs DSi mode");
        return;
    }
    sec_kv(s, ST_NONE, "eMMC size", "%lu sectors (%lu MB)", (unsigned long)A.hw.nand_sectors,
           (unsigned long)(A.hw.nand_sectors / 2048));
    sec_kv(s, ST_NONE, "Layout", "%s", A.hw.nand_ncsd ? "3DS TWL NAND (NCSD)" : "DSi");
    dm_emmc_describe(&A.hw, s, A.privacy);
    if (A.nand_done && A.info[INFO_NAND].ran)
        return; // details filled by run_nand()
    sec_note(s, "Run NAND Health for partitions, titles and system files.");
}

static void page_regs(dm_section *s)
{
    plat_regs r;
    plat_regs_read(&r);
    sec_head(s, "DSi SCFG");
    dm_scfg_describe(&A.hw, s);
    sec_head(s, "Video / power");
    sec_kv(s, ST_NONE, "POWCNT1", "%04X (LCD %s, 2D-A %s, 2D-B %s, 3D %s, %s on top)", r.powcnt1,
           (r.powcnt1 & 1) ? "on" : "off", (r.powcnt1 & 2) ? "on" : "off", (r.powcnt1 & 0x200) ? "on" : "off",
           (r.powcnt1 & 8) ? "on" : "off", (r.powcnt1 & 0x8000) ? "main" : "sub");
    sec_kv(s, ST_NONE, "DISPCNT A/B", "%08lX / %08lX", (unsigned long)r.dispcnt_a, (unsigned long)r.dispcnt_b);
    sec_kv(s, ST_NONE, "DISPSTAT", "%04X, VCOUNT %u", r.dispstat, r.vcount);
    char vr[64];
    size_t pos = 0;
    for (int i = 0; i < 9; i++)
        pos += (size_t)snprintf(vr + pos, sizeof(vr) - pos, "%c=%02X ", 'A' + i, r.vramcnt[i]);
    sec_kv(s, ST_NONE, "VRAMCNT", "%s", vr);
    sec_kv(s, ST_NONE, "EXMEMCNT", "%04X", r.exmemcnt);
    sec_head(s, "Interrupts / input");
    sec_kv(s, ST_NONE, "IME / IE / IF", "%u / %08lX / %08lX", r.ime, (unsigned long)r.ie, (unsigned long)r.iflags);
    sec_kv(s, ST_NONE, "KEYINPUT", "%04X", r.keyinput);
}

static void page_software(dm_section *s)
{
    sec_kv(s, ST_NONE, "DS Medic", "v%s, %s", DM_VERSION_STR, DM_EDITION_NAME);
    sec_kv(s, ST_NONE, "Built", "%s %s", __DATE__, __TIME__);
    sec_kv(s, ST_NONE, "SDK", "%s", DM_SDK_VERSION);
    sec_kv(s, ST_NONE, "Wi-Fi library", "%s", plat_wifi_lib_version());
    if (app_dsi())
    {
        app_identity();
        sec_kv(s, ST_NONE, "DSi System Menu", "%s", A.ident_sysver[0] ? A.ident_sysver : "unknown");
    }
    sec_kv(s, ST_NONE, "Started from", "%s", A.hw.argv0[0] ? A.hw.argv0 : "unknown (no argv)");
    uint8_t h[0x200];
    dm_nds_header nh;
    if (plat_own_header(h) && dm_nds_header_parse(h, sizeof(h), &nh))
    {
        sec_kv(s, ST_NONE, "ROM header", "\"%s\" %s, unit %s", nh.title, nh.gamecode, dm_unitcode_name(nh.unitcode));
        sec_kv(s, ST_NONE, "Header CRC", "%04X (%s)", nh.hdr_crc_stored, nh.hdr_crc_ok ? "ok" : "patched by loader");
    }
    if (A.hw.dldi_present)
        sec_kv(s, ST_NONE, "DLDI", "%s", A.hw.dldi_name);
    if (A.report_written)
        sec_kv(s, ST_NONE, "Last report", "%s", A.report_path);
    sec_kv(s, ST_NONE, "Privacy mode", "%s", A.privacy ? "on (IDs masked in report)" : "off");
}

void build_sysinfo(void)
{
    for (int i = 0; i < INFO_COUNT; i++)
    {
        if (i == INFO_NAND && A.nand_done && A.info[INFO_NAND].ran)
        {
            // keep the NAND details from the last scan
            dm_strlcpy(A.info[i].id, k_info_ids[i], sizeof(A.info[i].id));
            dm_strlcpy(A.info[i].title, k_info_titles[i], sizeof(A.info[i].title));
            continue;
        }
        sec_clear(&A.info[i]);
        sec_init(&A.info[i], k_info_ids[i], k_info_titles[i], 0);
        sec_unscored(&A.info[i]);
    }
    page_console(&A.info[INFO_CONSOLE]);
    page_cpu(&A.info[INFO_CPUMEM]);
    if (A.fw_read_ok)
        dm_fw_describe(&A.fwi, &A.info[INFO_FIRMWARE], A.privacy);
    else
        sec_kv(&A.info[INFO_FIRMWARE], ST_NONE, "Firmware", "not readable");
    if (A.fw_read_ok)
        dm_fw_describe_wifi(&A.fwi, &A.info[INFO_WIFI], A.privacy);
    sec_kv(&A.info[INFO_WIFI], ST_NONE, "Wi-Fi chip ID", "%04X", A.hw.a7.wifi_id);
    if (A.scan_done)
        sec_kv(&A.info[INFO_WIFI], ST_NONE, "Last scan", "%d network(s)", A.scan.n);
    page_power(&A.info[INFO_POWER]);
    page_clock(&A.info[INFO_CLOCK]);
    page_storage(&A.info[INFO_STORAGE]);
    if (!(A.nand_done && A.info[INFO_NAND].ran))
        page_nand(&A.info[INFO_NAND]);
    else
    {
        // prepend the eMMC identity once
        bool has = false;
        for (int i = 0; i < A.info[INFO_NAND].nlines; i++)
            if (strstr(A.info[INFO_NAND].lines[i].text, "eMMC"))
                has = true;
        if (!has)
            dm_emmc_describe(&A.hw, &A.info[INFO_NAND], A.privacy);
    }
    if (!A.sec[SEC_SLOTS].ran)
        run_slots();
    sec_copy_lines(&A.info[INFO_SLOTS], &A.sec[SEC_SLOTS]);
    page_regs(&A.info[INFO_REGS]);
    page_software(&A.info[INFO_SOFTWARE]);
    for (int i = 0; i < INFO_COUNT; i++)
    {
        A.info[i].scored = false;
        sec_finish(&A.info[i]);
    }
    A.info_built = true;
}

static void sysinfo_refresh(int idx)
{
    (void)idx;
    build_sysinfo();
}

// The obvious way to see the serial numbers and MAC address: Y in System Info.
static const char *ids_label(void)
{
    return A.privacy ? "Y: Show serials & MAC" : "Y: Hide serials & MAC";
}

static const char *ids_short(void)
{
    return A.privacy ? "show IDs" : "hide IDs";
}

static bool ids_toggle(int idx)
{
    (void)idx;
    if (A.privacy)
    {
        bool yes = ask_yes_no("Show IDs?",
                              "Serial numbers, MAC addresses, network names and the user name are shown as they "
                              "are, and go into reports you save while they are shown.\n\nThe DSi's console ID "
                              "is never shown. They are hidden again when DS Medic starts next time.",
                              "Show", "Back");
        if (!yes)
            return true; // draw the page again after the question
    }
    app_privacy(!A.privacy);
    build_sysinfo();
    return true;
}

void sysinfo_screen(void)
{
    build_sysinfo();
    dm_section *list[INFO_COUNT];
    for (int i = 0; i < INFO_COUNT; i++)
        list[i] = &A.info[i];
    static const view_opts k_opts = { ids_label, ids_short, ids_toggle };
    view_sections_opts(list, INFO_COUNT, 0, sysinfo_refresh, &k_opts);
}
