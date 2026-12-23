// DS Medic - what the registers of the console's chips say, as lines for
// System Info: the power chip of a DS (and of a DSi in DS mode), the DSi's
// BPTWL chip, its SCFG registers, and the clock chip.
//
// The registers and their bits are described in GBATEK: "DS Power Management
// Device", "DSi SCFG", "DSi I2C Device 4Ah (BPTWL chip)" and "DS Real-Time
// Clock".
// SPDX-License-Identifier: MIT
#include "console.h"
#include "lang.h"

#include <stdio.h>

void dm_rtc_decode_datetime(const uint8_t dt[7], int *year, int *mon, int *day, int *wday, int *hour, int *min,
                            int *sec, bool *valid)
{
    bool ok = true;
    uint8_t h = dt[4] & 0x3F; // bit 6 is the AM/PM flag
    for (int i = 0; i < 7; i++)
    {
        uint8_t v = (i == 4) ? h : (uint8_t)(dt[i] & (i == 6 || i == 5 ? 0x7F : 0xFF));
        if (!dm_bcd_valid(v))
            ok = false;
    }
    int y = 2000 + (int)dm_bcd2bin(dt[0]);
    int mo = (int)dm_bcd2bin(dt[1] & 0x1F);
    int d = (int)dm_bcd2bin(dt[2] & 0x3F);
    int wd = dt[3] & 7;
    int hh = (int)dm_bcd2bin(h);
    int mi = (int)dm_bcd2bin(dt[5] & 0x7F);
    int ss = (int)dm_bcd2bin(dt[6] & 0x7F);
    if (mo < 1 || mo > 12 || d < 1 || d > 31 || hh > 23 || mi > 59 || ss > 59 || wd > 6)
        ok = false;
    if (year)
        *year = y;
    if (mon)
        *mon = mo;
    if (day)
        *day = d;
    if (wday)
        *wday = wd;
    if (hour)
        *hour = hh;
    if (min)
        *min = mi;
    if (sec)
        *sec = ss;
    if (valid)
        *valid = ok;
}

static void bits_line(dm_section *s, const char *key, uint32_t v, const char *const *names, int nbits)
{
    char buf[200];
    size_t pos = 0;
    buf[0] = '\0';
    for (int b = 0; b < nbits; b++)
    {
        if (!names[b] || !((v >> b) & 1))
            continue;
        int w = snprintf(buf + pos, sizeof(buf) - pos, "%s%s", pos ? ", " : "", names[b]);
        if (w < 0 || (size_t)w >= sizeof(buf) - pos)
            break;
        pos += (size_t)w;
    }
    sec_kv(s, ST_NONE, key, "%s", pos ? buf : "(none)");
}

void dm_scfg_describe(const dm_hwinfo *hw, dm_section *s)
{
    static const char *ext9[32] = {
        [0] = "DMA",       [1] = "Geometry", [2] = "Renderer", [3] = "2D",       [4] = "Divider",
        [7] = "Card",      [8] = "IRQ",      [12] = "LCD",     [13] = "VRAM",    [16] = "NDMA",
        [17] = "Camera",   [18] = "DSP",     [24] = "Slot1b",  [25] = "NWRAM",   [31] = "SCFG/MBK",
    };
    static const char *ext7[32] = {
        [0] = "DMA",    [1] = "SndDMA", [2] = "Sound",  [7] = "Card",   [8] = "IRQ",    [9] = "SPI 8MHz",
        [10] = "SndDMAx", [12] = "LCD", [13] = "VRAM",  [16] = "NDMA",  [17] = "AES",   [18] = "SD/MMC",
        [19] = "SDIO WiFi", [20] = "Mic", [21] = "SNDEXCNT", [22] = "I2C", [23] = "GPIO", [24] = "Slot1b",
        [25] = "NWRAM", [31] = "SCFG/MBK",
    };
    if (!hw->scfg9_ok && !hw->a7.scfg_ok)
    {
        sec_kv(s, ST_NONE, "SCFG", "not present (DS mode)");
        return;
    }
    if (hw->scfg9_ok)
    {
        sec_kv(s, ST_NONE, "SCFG_EXT9", "%08lX", (unsigned long)hw->scfg_ext9);
        bits_line(s, " ARM9 ext", hw->scfg_ext9, ext9, 32);
        static const char *ram[4] = { "4 MB", "4 MB", "16 MB", "32 MB" };
        sec_kv(s, ST_NONE, " RAM limit", "%s", ram[(hw->scfg_ext9 >> 14) & 3]);
        sec_kv(s, ST_NONE, "SCFG_CLK9", "%04X (ARM9 %s MHz%s%s)", hw->scfg_clk9, (hw->scfg_clk9 & 1) ? "134" : "67",
               (hw->scfg_clk9 & 2) ? ", DSP clk" : "", (hw->scfg_clk9 & 4) ? ", Cam clk" : "");
        sec_kv(s, ST_NONE, "SCFG_ROM9", "%02X (ARM9 BIOS %s)", hw->scfg_rom9, (hw->scfg_rom9 & 2) ? "NTR" : "TWL");
        sec_kv(s, ST_NONE, "SCFG_MC", "%04X (slot-1 %s, power %s)", hw->scfg_mc9, (hw->scfg_mc9 & 1) ? "empty" : "card",
               (const char *[]){ "off", "reset", "on", "req.off" }[(hw->scfg_mc9 >> 2) & 3]);
    }
    const dm_arm7_info *a7 = &hw->a7;
    if (a7->scfg_ok)
    {
        sec_kv(s, ST_NONE, "SCFG_EXT7", "%08lX", (unsigned long)a7->scfg_ext7);
        bits_line(s, " ARM7 ext", a7->scfg_ext7, ext7, 32);
        sec_kv(s, ST_NONE, "SCFG_ROM7", "%04X", a7->scfg_rom7);
        sec_kv(s, ST_NONE, "SCFG_CLK7", "%04X (SD %s, AES %s)", a7->scfg_clk7, (a7->scfg_clk7 & 1) ? "on" : "off",
               (a7->scfg_clk7 & 4) ? "on" : "off");
        sec_kv(s, ST_NONE, "SCFG_JTAG", "%04X", a7->scfg_jtag);
        sec_kv(s, ST_NONE, "SCFG_WL", "%04X (Wi-Fi %s)", a7->scfg_wl, (a7->scfg_wl & 1) ? "on" : "off");
        sec_kv(s, ST_NONE, "SCFG_OP", "%04X (%s)", a7->scfg_op,
               (a7->scfg_op & 3) == 0 ? "retail" : ((a7->scfg_op & 3) == 1 ? "debugger (Panda)" : "development"));
        sec_kv(s, ST_NONE, "Card delays", "insert %04X, power-off %04X", a7->scfg_card_insert_delay,
               a7->scfg_card_pwroff_delay);
    }
    else if (hw->dsi_mode)
        sec_kv(s, ST_NONE, "SCFG (ARM7)", "locked by the loader");
}

void dm_pm_describe(const dm_hwinfo *hw, const dm_console *c, dm_section *s)
{
    const dm_arm7_info *a7 = &hw->a7;
    if (!a7->pm_ok)
    {
        sec_kv(s, ST_NONE, "Power mgmt", "not readable");
        return;
    }
    uint8_t r0 = a7->pm[0];
    if (c->dsi_family)
    {
        // Of these registers a DSi only uses the backlight switches. Levels and LEDs are the job of its power
        // controller, and the microphone belongs to the sound chip (GBATEK, "DS Power Management Device").
        sec_kv(s, ST_NONE, "PM reg 0", "%02X: top BL %s, bottom BL %s", r0, (r0 & 8) ? "on" : "off",
               (r0 & 4) ? "on" : "off");
        sec_kv(s, ST_NONE, "PM reg 1-5", "%02X %02X %02X %02X %02X (not used on a DSi)", a7->pm[1], a7->pm[2],
               a7->pm[3], a7->pm[4], a7->pm[5]);
        return;
    }
    sec_kv(s, ST_NONE, "PM reg 0", "%02X: amp %s, top BL %s, bottom BL %s", r0, (r0 & 1) ? "on" : "off",
           (r0 & 8) ? "on" : "off", (r0 & 4) ? "on" : "off");
    static const char *led[4] = { N_("steady"), "blink slow", "steady?", "blink fast" };
    sec_kv(s, ST_NONE, " Power LED", "%s", led[(r0 >> 4) & 3]);
    sec_kv(s, ST_NONE, "PM reg 1", "%02X: battery %s", a7->pm[1], (a7->pm[1] & 1) ? "LOW" : "ok");
    sec_kv(s, ST_NONE, "PM reg 2", "%02X: mic amp %s", a7->pm[2], (a7->pm[2] & 1) ? "on" : "off");
    static const char *gain[4] = { "20x", "40x", "80x", "160x" };
    sec_kv(s, ST_NONE, "PM reg 3", "%02X: mic gain %s", a7->pm[3], gain[a7->pm[3] & 3]);
    if (c->backlight_levels == 4 || (a7->pm[4] & 0x40))
        sec_kv(s, ST_NONE, "PM reg 4", "%02X: backlight %u/3, ext power %s", a7->pm[4], a7->pm[4] & 3,
               (a7->pm[4] & 8) ? "yes" : "no");
    else
        sec_kv(s, ST_NONE, "PM reg 4", "%02X", a7->pm[4]);
    sec_kv(s, ST_NONE, "PM reg 5", "%02X", a7->pm[5]);
}

void dm_bptwl_describe(const dm_hwinfo *hw, dm_section *s)
{
    const dm_arm7_info *a7 = &hw->a7;
    if (!a7->bptwl_ok)
    {
        sec_kv(s, ST_NONE, "BPTWL", "not available");
        return;
    }
    const uint8_t *r = a7->bptwl;
    // Index into dm_bptwl_regs[]: 0x00 ver, 0x20 battery (6), 0x40 vol (10), 0x41 BL (11)
    sec_kv(s, ST_NONE, "BPTWL version", "%02X", r[0]);
    sec_kv(s, ST_NONE, "Battery reg", "%02X (level %u/15%s)", r[6], r[6] & 15, (r[6] & 0x80) ? ", charging" : "");
    sec_kv(s, ST_NONE, "Volume", "%u/31 (reg %02X)", r[10] & 0x1F, r[10]);
    sec_kv(s, ST_NONE, "Backlight", "%u/4 (reg %02X)", r[11] & 7, r[11]);
    sec_kv(s, ST_NONE, "Cam LED", "reg 30=%02X 31=%02X", r[8], r[9]);
    char line[80];
    for (int row = 0; row < DM_BPTWL_NREGS; row += 8)
    {
        size_t pos = 0;
        for (int i = row; i < row + 8 && i < DM_BPTWL_NREGS; i++)
        {
            // 10h holds IRQ flags that clear on read: the ARM7 never reads it.
            if (dm_bptwl_regs[i] == 0x10)
                pos += (size_t)snprintf(line + pos, sizeof(line) - pos, "10=-- ");
            else
                pos += (size_t)snprintf(line + pos, sizeof(line) - pos, "%02X=%02X ", dm_bptwl_regs[i], r[i]);
        }
        sec_note(s, "%s", line);
    }
}

void dm_rtc_describe(const dm_hwinfo *hw, dm_section *s)
{
    const dm_arm7_info *a7 = &hw->a7;
    if (!a7->rtc_ok)
    {
        sec_kv(s, ST_NONE, "RTC", "no response");
        return;
    }
    int y, mo, d, wd, h, mi, se;
    bool ok;
    dm_rtc_decode_datetime(a7->rtc_dt, &y, &mo, &d, &wd, &h, &mi, &se, &ok);
    if (!(a7->rtc_stat1 & 2) && (a7->rtc_dt[4] & 0x40)) // 12-hour mode: hour 0-11 + PM flag
        h = h % 12 + 12;
    if (ok)
        sec_kv(s, ST_NONE, "RTC time", "%04d-%02d-%02d %s %02d:%02d:%02d", y, mo, d, dm_weekday_name(wd), h, mi, se);
    else
        sec_kv(s, ST_NONE, "RTC time", "invalid (%02X %02X %02X %02X %02X %02X %02X)", a7->rtc_dt[0], a7->rtc_dt[1],
               a7->rtc_dt[2], a7->rtc_dt[3], a7->rtc_dt[4], a7->rtc_dt[5], a7->rtc_dt[6]);
    uint8_t s1 = a7->rtc_stat1, s2 = a7->rtc_stat2;
    sec_kv(s, ST_NONE, "RTC status 1", "%02X: %s, POC %d, BLD %d", s1, (s1 & 2) ? "24h" : "12h", (s1 >> 7) & 1,
           (s1 >> 6) & 1);
    sec_kv(s, ST_NONE, "RTC status 2", "%02X: INT1 mode %u, INT2 %s, test %d", s2, s2 & 0xF, (s2 & 0x40) ? "on" : "off",
           (s2 >> 7) & 1);
    sec_kv(s, ST_NONE, "RTC alarm 1", "%02X %02X %02X", a7->rtc_alarm1[0], a7->rtc_alarm1[1], a7->rtc_alarm1[2]);
    sec_kv(s, ST_NONE, "RTC alarm 2", "%02X %02X %02X", a7->rtc_alarm2[0], a7->rtc_alarm2[1], a7->rtc_alarm2[2]);
    sec_kv(s, ST_NONE, "RTC adjust", "%02X, free reg %02X", a7->rtc_adjust, a7->rtc_free);
}
