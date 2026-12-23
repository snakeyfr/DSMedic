// DS Medic in the simulator - the console: its firmware chip, battery,
// backlight, LED and POWER button, and what else the ARM7 reports.
// SPDX-License-Identifier: MIT
#include "sim.h"
#include "hash.h"

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static uint8_t *g_fw;
static uint32_t g_fw_size;
dm_arm7_info sim_a7;
static int g_backlight = 3;

static void put_user(uint8_t *u, uint16_t counter)
{
    memset(u, 0, 0x100);
    dm_wr16le(u + 0x00, 5);
    u[0x02] = 11; // pink
    u[0x03] = 4;
    u[0x04] = 15;
    const char *name = "Medic";
    for (size_t i = 0; i < 5; i++)
        dm_wr16le(u + 0x06 + i * 2, (uint16_t)name[i]);
    dm_wr16le(u + 0x1A, 5);
    const char *msg = "DS Medic test unit";
    for (size_t i = 0; i < strlen(msg); i++)
        dm_wr16le(u + 0x1C + i * 2, (uint16_t)msg[i]);
    dm_wr16le(u + 0x50, (uint16_t)strlen(msg));
    u[0x52] = 7;
    u[0x53] = 30;
    dm_wr16le(u + 0x58, 0x02DF);
    dm_wr16le(u + 0x5A, 0x032C);
    u[0x5C] = 0x20;
    u[0x5D] = 0x20;
    dm_wr16le(u + 0x5E, 0x0D3B);
    dm_wr16le(u + 0x60, 0x0CE7);
    u[0x62] = 0xE0;
    u[0x63] = 0xA0;
    // a language that DS games do not know (6 Chinese, 7 Korean) stands in the extended settings too
    dm_wr16le(u + 0x64, (uint16_t)((O.language > 5 ? 1 : O.language) | (2 << 4) | 0xFC00));
    u[0x66] = 26;
    dm_wr16le(u + 0x70, counter);
    dm_wr16le(u + 0x72, dm_crc16(0xFFFF, u, 0x70));
    if (O.language > 5)
    {
        u[0x74] = 1;
        u[0x75] = (uint8_t)O.language;
        dm_wr16le(u + 0x76, 0xBE);
        memset(u + 0x78, 0xFF, 0x100 - 0x78);
        dm_wr16le(u + 0xFE, dm_crc16(0xFFFF, u + 0x74, 0x8A));
    }
}

static void make_firmware(void)
{
    bool dsi_fam = O.prof == P_DSI || O.prof == P_DSI_DSMODE || O.prof == P_3DS;
    g_fw_size = dsi_fam ? 128 * 1024 : 256 * 1024;
    g_fw = malloc(g_fw_size);
    memset(g_fw, 0xFF, g_fw_size);
    memset(g_fw, 0, 0x200);
    memcpy(g_fw + 0x08, "MACP", 4);
    static const uint8_t stamp_lite[5] = { 0x33, 0x21, 0x05, 0x02, 0x06 };
    static const uint8_t stamp_dsi[5] = { 0x00, 0x12, 0x01, 0x03, 0x08 };
    memcpy(g_fw + 0x18, dsi_fam ? stamp_dsi : stamp_lite, 5);
    g_fw[0x1D] = dsi_fam ? 0x57 : (O.prof == P_DS ? 0xFF : 0x20);
    uint32_t uoff = g_fw_size - 0x200;
    dm_wr16le(g_fw + 0x20, (uint16_t)(uoff / 8));
    dm_wr16le(g_fw + 0x2C, 0x138);
    g_fw[0x2F] = O.prof == P_3DS ? 34 : (dsi_fam ? (O.wifi_board == 2 ? 24 : 15) : 5);
    static const uint8_t mac[6] = { 0x00, 0x09, 0xBF, 0x12, 0x34, 0x56 };
    memcpy(g_fw + 0x36, mac, 6);
    dm_wr16le(g_fw + 0x3C, 0x3FFE);
    g_fw[0x40] = 3;
    g_fw[0x41] = 0x94;
    g_fw[0x42] = 0x29;
    dm_wr16le(g_fw + 0x2A, dm_crc16(0, g_fw + 0x2C, 0x138));
    if (O.fw_bad_crc)
        g_fw[0x2B] ^= 0x5A;
    for (int i = 0x17C; i < 0x200; i++)
        g_fw[i] = 0xFF;
    if (dsi_fam)
    {
        g_fw[0x1FD] = O.wifi_board >= 0 ? (uint8_t)O.wifi_board : (O.prof == P_3DS ? 3 : 1);
        g_fw[0x1FE] = 0x20;
    }
    put_user(g_fw + uoff, 20);
    put_user(g_fw + uoff + 0x100, 21);
    if (O.fw_bad_copy)
        g_fw[uoff + 0x100 + 0x10] ^= 0x33; // copy B (the newer one) fails its CRC
    if (O.fw_bad_copies)
        g_fw[uoff + 0x10] ^= 0x33;
    // WFC slot 1: DS mode can only join open/WEP networks, so the DS-mode
    // profiles use the WEP router seen in the scan
    uint8_t *ap = g_fw + uoff - 0x400;
    memset(ap, 0, 0x100);
    const char *ssid = prof_dsi_mode() ? "HomeNet" : "OldRouter";
    memcpy(ap + 0x40, ssid, strlen(ssid));
    ap[0xE7] = prof_dsi_mode() ? 0x00 : 0x01;
    ap[0xE8] = (uint8_t)strlen(ssid); // SSID length
    ap[0xC0] = 192, ap[0xC1] = 168, ap[0xC2] = 1, ap[0xC3] = 50;
    dm_wr16le(ap + 0xEA, 1400);
    dm_wr16le(ap + 0xFE, dm_crc16(0, ap, 0xFE));
}

void build_profile(void)
{
    make_firmware();
    memset(&sim_a7, 0, sizeof(sim_a7));
    sim_a7.magic = DM_ARM7_MAGIC;
    sim_a7.dsi_mode = prof_dsi_mode();
    sim_a7.pm_ok = 1;
    sim_a7.pm[0] = 0x0D;
    sim_a7.pm[1] = 0x00;
    sim_a7.pm[2] = 0x01;
    sim_a7.pm[3] = 0x00;
    switch (O.prof)
    {
    case P_DS:
        sim_a7.wifi_id = 0x1440;
        sim_a7.pm[4] = 0x00;
        sim_a7.pm[5] = 0x00;
        g_backlight = 5;
        break;
    case P_DSLITE:
        sim_a7.wifi_id = 0xC340;
        sim_a7.pm[4] = 0x43; // DS Lite style, brightness 3 of 0..3
        sim_a7.pm[5] = 0x03;
        g_backlight = 5;
        break;
    default: // DSi family
        sim_a7.wifi_id = 0xC340;
        sim_a7.pm[4] = 0x40;
        sim_a7.pm[5] = 0x00;
        g_backlight = 3;
        break;
    }
    if (prof_dsi_mode())
    {
        sim_a7.scfg_ok = 1;
        sim_a7.scfg_rom7 = 0x0101;
        sim_a7.scfg_clk7 = 0x0187;
        sim_a7.scfg_ext7 = 0x93FFFB06;
        sim_a7.scfg_mc = 0x0008;
        sim_a7.scfg_wl = 0x0001;
        sim_a7.scfg_op = 0x0000;
        sim_a7.bptwl_ok = 1;
        static const uint8_t bp[DM_BPTWL_NREGS] = { 0x33, 0x00, 0x50, 0x00, 0x00, 0x00, 0x0F, 0x00, 0x01, 0x00,
                                                    0x00, 0x02, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
                                                    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
                                                    0x00, 0x00 };
        memcpy(sim_a7.bptwl, bp, sizeof(bp));
        for (int i = 0; i < DM_BPTWL_NREGS; i++)
            if (dm_bptwl_regs[i] == 0x41)
                sim_a7.bptwl[i] = (uint8_t)(g_backlight - 1);
        sim_a7.cid_ok = 1;
        sim_a7.cid_parsed_ok = 1;
        static const uint8_t cid_be[16] = { 0x15, 0x01, 0x00, 0x4D, 0x41, 0x47, 0x32, 0x47, 0x43,
                                            0x11, 0x0B, 0xAD, 0xC0, 0xDE, 0x7A, 0x00 };
        memcpy(sim_a7.cid_parsed, cid_be, 16);
        for (int i = 0; i < 16; i++)
            sim_a7.cid[i] = cid_be[15 - i];
        sim_a7.consoleid_ok = 1;
        sim_a7.emmc_sectors = 0x77000;
        sim_a7.sd_cid_ok = 1;
        static const uint8_t sd_cid[16] = { 0x03, 'S', 'D', 'S', 'C', '3', '2', 'G', 0x80,
                                            0x12, 0x34, 0x56, 0x78, 0x01, 0x36, 0x00 };
        memcpy(sim_a7.sd_cid, sd_cid, 16);
        sim_a7.sd_sectors = 62333952;
    }
    else
    {
        sim_a7.tsc_ok = 1;
        sim_a7.tsc_temp = O.temp10 * 4096 / 10; // 20.12 fixed point
    }
    static const uint32_t k_chip[] = { [P_DSI] = 0x204011, [P_DSI_DSMODE] = 0x204011, [P_3DS] = 0x62620C, [P_DS] = 0x204012, [P_DSLITE] = 0x205012 };
    sim_a7.jedec = O.fw_chip ? O.fw_chip : k_chip[O.prof];
    sim_a7.fw_ok = 1;
    sim_a7.fw_status = 0x00;
}

bool plat_arm7(int cmd, uint32_t arg, dm_arm7_info *out)
{
    (void)arg;
    if (!out)
        return true;
    *out = sim_a7;
    out->last_cmd = (uint32_t)cmd;
    out->arm7_frames = sim_frames;
    rtc_fill(out);
    if (prof_dsi_mode())
        for (int i = 0; i < DM_BPTWL_NREGS; i++)
            if (dm_bptwl_regs[i] == 0x41)
                out->bptwl[i] = (uint8_t)(g_backlight - 1);
    return true;
}

void plat_hwinfo(dm_hwinfo *hw)
{
    memset(hw, 0, sizeof(*hw));
    hw->dsi_mode = prof_dsi_mode();
    hw->arm7_ok = plat_arm7(DM_CMD_PROBE, 0, &hw->a7);
    if (hw->dsi_mode)
    {
        hw->scfg9_ok = true;
        hw->scfg_rom9 = 0x01;
        hw->scfg_clk9 = 0x0187;
        hw->scfg_ext9 = 0x8307F100;
        hw->scfg_mc9 = 0x0008;
        hw->ram_bytes = (O.prof == P_3DS ? 32u : 16u) << 20;
        hw->nand_ok = O.nand[0] != 0;
        hw->nand_sectors = 0x77000;
        hw->nand_ncsd = O.prof == P_3DS;
    }
    else
        hw->ram_bytes = 4u << 20;
    hw->heap_total = hw->ram_bytes - (512u << 10);
    hw->heap_free = plat_heap_free();
    hw->stack_free = 12 * 1024;
    dm_strlcpy(hw->argv0, hw->dsi_mode ? "sd:/_nds/DSMedic.nds" : "fat:/DSMedic.nds", sizeof(hw->argv0));
    dm_dldi_info d;
    plat_dldi(&d);
    hw->dldi_present = dm_dldi_patched(&d);
    dm_strlcpy(hw->dldi_name, d.name, sizeof(hw->dldi_name));
    memcpy(hw->dldi_iotype, d.io_type, sizeof(hw->dldi_iotype));
    hw->dldi_features = d.features;
    hw->powcnt1 = 0x820F;
    hw->exmemcnt = hw->dsi_mode ? 0xE880 : 0x6800;
}

bool plat_firmware_read(uint32_t off, void *buf, uint32_t len)
{
    if (off + len > g_fw_size)
        return false;
    memcpy(buf, g_fw + off, len);
    return true;
}

bool plat_firmware_write(uint32_t off, const void *buf, uint32_t len)
{
    if ((off & 0xFF) || (len & 0xFF) || off + len > g_fw_size)
        return false;
    if (O.fw_write_fail)
    {
        // the page program fails half-way (the ARM7 reports a verify error)
        memcpy(g_fw + off, buf, len / 2);
        return false;
    }
    memcpy(g_fw + off, buf, len);
    return true;
}

uint8_t plat_battery_raw(void)
{
    uint8_t raw = O.battery_raw >= 0 ? (uint8_t)O.battery_raw : 0x0F;
    if (sim_charger)
        raw |= 0x80;
    if (O.batt_sag > 0 && g_backlight >= 5 && !(raw & 0x80))
    {
        // a worn battery: its voltage drops under load (full backlight)
        if (!prof_dsi_mode())
            return (uint8_t)((raw & 0xF0) | 0x03); // DS mode: LOW
        static const uint8_t k_codes[5] = { 0x01, 0x03, 0x07, 0x0B, 0x0F };
        int lv = raw & 0x0F, bars = lv >= 0xF ? 4 : lv >= 0xB ? 3 : lv >= 7 ? 2 : lv >= 3 ? 1 : 0;
        bars = DM_MAX(0, bars - O.batt_sag);
        return (uint8_t)((raw & 0xF0) | k_codes[bars]);
    }
    return raw;
}

bool plat_backlight(int level)
{
    g_backlight = level;
    return true;
}

int plat_backlight_get(void)
{
    return g_backlight;
}

void plat_led(int mode)
{
    (void)mode;
}

bool sim_awake; // the lid does not put the console to sleep

void plat_sleep_allowed(bool allow)
{
    // The switch does not count: the inner one of two would switch sleeping
    // on again in the middle of what the outer one guards.
    if (!allow && sim_awake)
        die("sleeping is switched off twice");
    sim_awake = !allow;
}

// A line in the run's faults.txt, for the tests.
void sim_note(const char *fmt, ...)
{
    char path[1100];
    snprintf(path, sizeof(path), "%s/faults.txt", O.out);
    FILE *f = fopen(path, "a");
    if (!f)
        return;
    va_list ap;
    va_start(ap, fmt);
    vfprintf(f, fmt, ap);
    va_end(ap);
    fputc('\n', f);
    fclose(f);
}

static bool g_hold, g_power; // the POWER button has to wait; it was pressed (script: "power")

void power_button(void)
{
    if (g_hold)
        sim_note("POWER button: waits");
    g_power = true;
    if (!g_hold)
        finish(0, "power");
}

void plat_critical(bool on)
{
    plat_sleep_allowed(!on);
    g_hold = on;
    if (!on && g_power)
        finish(0, "power");
}

uint32_t plat_heap_free(void)
{
    return prof_dsi_mode() ? 12u << 20 : (3u << 20) - (256u << 10);
}
