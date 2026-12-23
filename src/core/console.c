// DS Medic - console identification and hardware register decoders.
//
// The registers and their bits are described in GBATEK: "DS Power Management
// Device", "DSi SCFG", "DSi I2C Device 4Ah (BPTWL chip)" and "DS Real-Time
// Clock"; the manufacturers of the NAND chips in "DSi eMMC CID".
// SPDX-License-Identifier: MIT
#include "console.h"
#include "lang.h"

#include <ctype.h>
#include <stdio.h>

const char *dm_model_name(dm_model m)
{
    switch (m)
    {
        case DM_MODEL_DS:
            return "Nintendo DS";
        case DM_MODEL_DS_LITE:
            return "Nintendo DS Lite";
        case DM_MODEL_IQUE_DS:
            return "iQue DS";
        case DM_MODEL_IQUE_LITE:
            return "iQue DS Lite";
        case DM_MODEL_DSI:
            return "Nintendo DSi / DSi XL";
        case DM_MODEL_3DS:
            return "Nintendo 3DS/2DS family";
        case DM_MODEL_DSI_FAMILY:
            return "DSi/3DS family (DS mode)";
        default:
            return "Unknown console";
    }
}

const char *dm_region_name(int region)
{
    static const char *names[] = { "Japan", "USA", "Europe", "Australia", "China", "Korea" };
    if (region >= 0 && region < (int)DM_ARRAY_LEN(names))
        return names[region];
    return "Unknown";
}

const char *dm_weekday_name(int wday)
{
    static const char *names[] = { "Sun", "Mon", "Tue", "Wed", "Thu", "Fri", "Sat" };
    return (wday >= 0 && wday < 7) ? names[wday] : "???";
}

void dm_console_identify(const dm_hwinfo *hw, const dm_fw_info *fw, dm_console *c)
{
    memset(c, 0, sizeof(*c));
    c->dsi_mode = hw->dsi_mode;
    const dm_arm7_info *a7 = &hw->a7;
    uint16_t wid = a7->wifi_id;

    // DSi family test (facts: GBATEK + GodMode9i research). PM register 5
    // reads 00h only on DSi/3DS; the original DS has W_ID 1440h. The DSi
    // firmware's console byte is 57h.
    bool family = hw->dsi_mode;
    bool fw_ok = fw && fw->valid;
    if (!family && fw_ok && fw->generated_by_emulator)
    {
        // Emulator-made firmware states the emulated model; emulators such
        // as melonDS do not mirror PM register 4 at register 5.
        family = fw->console_type == 0x57;
    }
    else if (!family)
    {
        if (hw->arm7_ok && a7->pm_ok && wid != 0x1440 && wid != 0x0000 && wid != 0xFFFF && a7->pm[5] == 0)
            family = true;
        if (fw_ok && fw->console_type == 0x57)
            family = true;
    }
    c->dsi_family = family;

    if (family)
    {
        bool is3ds = hw->nand_ncsd || (fw && dm_fw_is_3ds(fw));
        c->is_3ds = is3ds;
        if (is3ds)
            c->model = DM_MODEL_3DS;
        else if (hw->dsi_mode || (fw_ok && fw->dsi_family_fw && (fw->wifi_board == 1 || fw->wifi_board == 2)))
            c->model = DM_MODEL_DSI; // in DS mode its Wi-Fi board tells: a 3DS has another one
        else
            c->model = DM_MODEL_DSI_FAMILY;
    }
    else if (hw->arm7_ok && wid == 0x1440)
    {
        c->model = DM_MODEL_DS;
        c->cpu20 = a7->pm_ok && (a7->pm[4] & 0xF0) == 0x40;
        if (fw && fw->valid && fw->console_type == 0x43)
            c->model = DM_MODEL_IQUE_DS;
    }
    else if (hw->arm7_ok && wid == 0xC340)
    {
        c->model = DM_MODEL_DS_LITE;
        if (fw && fw->valid && fw->console_type == 0x63)
            c->model = DM_MODEL_IQUE_LITE;
    }
    else if (fw && fw->valid)
    {
        // ARM7 data unavailable: fall back to the firmware console byte.
        switch (fw->console_type)
        {
            case 0xFF:
            case 0x00:
                c->model = DM_MODEL_DS;
                break;
            case 0x20:
            case 0x35:
            case 0x01:
                c->model = DM_MODEL_DS_LITE;
                break;
            case 0x43:
                c->model = DM_MODEL_IQUE_DS;
                break;
            case 0x63:
                c->model = DM_MODEL_IQUE_LITE;
                break;
            default:
                c->model = DM_MODEL_UNKNOWN;
        }
    }

    dm_strlcpy(c->name, dm_model_name(c->model), sizeof(c->name));
    if (c->model == DM_MODEL_DS && c->cpu20)
        dm_strlcpy(c->name, "Nintendo DS (late model)", sizeof(c->name));
    static const char *shorts[] = { "?", "DS", "DS Lite", "iQue DS", "iQue Lite", "DSi", "3DS", "DSi/3DS" };
    dm_strlcpy(c->short_name, shorts[c->model], sizeof(c->short_name));

    // Retail vs. development hardware (SCFG_OP bits 0-1, DSi only)
    if (family && a7->scfg_ok)
    {
        c->retail = (a7->scfg_op & 3) == 0;
        c->dev_unit = !c->retail;
    }
    else
        c->retail = true;

    // Memory and CPU clock
    if (hw->dsi_mode)
    {
        // Retail DSi: 16 MB. The 3DS and DSi development units expose 32 MB
        // (the SCFG RAM-limit field alone is not reliable for this).
        c->ram_mb = (c->is_3ds || c->dev_unit) ? 32 : 16;
        if (hw->ram_bytes)
            c->ram_mb = (int)(hw->ram_bytes >> 20);
        c->cpu_mhz = (hw->scfg_clk9 & 1) ? 134 : 67;
    }
    else
    {
        c->ram_mb = hw->ram_bytes ? (int)(hw->ram_bytes >> 20) : 4;
        c->cpu_mhz = 67;
    }

    // Feature matrix
    c->has_nand = hw->dsi_mode && hw->nand_ok && !hw->nand_ncsd;
    c->has_sd = hw->dsi_mode;
    c->has_cameras = hw->dsi_mode && (hw->scfg_ext9 & (1u << 17)) != 0;
    c->has_bptwl = hw->dsi_mode;
    c->has_wpa = hw->dsi_mode;
    c->battery_levels = hw->dsi_mode;
    if (family)
        c->backlight_levels = 5;
    else if (c->model == DM_MODEL_DS_LITE || c->model == DM_MODEL_IQUE_LITE || c->cpu20)
        c->backlight_levels = 4;
    else
        c->backlight_levels = 2;

    // Emulators
    if (fw && fw->generated_by_emulator)
        dm_strlcpy(c->emulator, "melonDS", sizeof(c->emulator));
    else // its name without the version
        snprintf(c->emulator, sizeof(c->emulator), "%.*s", (int)strcspn(hw->emulator_id, " "), hw->emulator_id);
}

void dm_emulator_id(const uint8_t raw[16], char out[17])
{
    int n = 0;
    while (n < 16 && raw[n] >= 0x20 && raw[n] < 0x7F)
        n++;
    bool rest = true; // nothing but zeros after the text
    for (int i = n; i < 16; i++)
        rest = rest && raw[i] == 0;
    memset(out, 0, 17);
    if (n >= 4 && rest && isalpha(raw[0]))
        memcpy(out, raw, (size_t)n);
}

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

const char *dm_mmc_vendor(uint8_t mid)
{
    switch (mid)
    {
        case 0x02:
        case 0x11:
            return "Toshiba/Kioxia";
        case 0x13:
            return "Micron";
        case 0x15:
            return "Samsung";
        case 0x45:
            return "SanDisk";
        case 0x70:
            return "Kingston";
        case 0x90:
            return "SK Hynix";
        case 0xFE:
            return "ST/Numonyx";
        default:
            return "Unknown";
    }
}

bool dm_cid_decode(const uint8_t be[16], dm_mmc_cid *o)
{
    memset(o, 0, sizeof(*o));
    o->mid = be[0];
    o->oid = be[2];
    memcpy(o->pnm, be + 3, 6);
    o->pnm[6] = '\0';
    o->prv = be[9];
    o->psn = dm_rd32be(be + 10);
    o->month = be[14] >> 4;
    o->year = 1997 + (be[14] & 0xF);
    bool printable = true;
    for (int i = 0; i < 6; i++)
    {
        uint8_t ch = (uint8_t)o->pnm[i];
        if (ch == 0)
            break;
        if (ch < 0x20 || ch > 0x7E)
            printable = false;
    }
    o->valid = printable && o->mid != 0x00 && o->mid != 0xFF && o->month >= 1 && o->month <= 12;
    return o->valid;
}

void dm_cid_from_raw(const uint8_t raw[16], uint8_t be[16])
{
    // The DSi SD/MMC controller returns the 120 CID bits without the CRC,
    // little-endian: raw[0] = bits 15..8 (MDT) ... raw[14] = bits 127..120.
    for (int i = 0; i < 15; i++)
        be[i] = raw[14 - i];
    be[15] = 0;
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

bool dm_emmc_cid(const dm_hwinfo *hw, dm_mmc_cid *cid)
{
    const dm_arm7_info *a7 = &hw->a7;
    uint8_t be[16];
    bool ok = false;
    memset(cid, 0, sizeof(*cid));
    if (a7->cid_parsed_ok)
        ok = dm_cid_decode(a7->cid_parsed, cid);
    if (!ok && a7->cid_ok)
    {
        dm_cid_from_raw(a7->cid, be);
        ok = dm_cid_decode(be, cid);
    }
    if (!ok && a7->cid_ok)
        ok = dm_cid_decode(a7->cid, cid);
    return ok;
}

void dm_emmc_describe(const dm_hwinfo *hw, dm_section *s, bool privacy)
{
    const dm_arm7_info *a7 = &hw->a7;
    if (!a7->cid_ok && !a7->cid_parsed_ok)
    {
        sec_kv(s, ST_NONE, "eMMC CID", "not available");
        return;
    }
    dm_mmc_cid cid;
    bool ok = dm_emmc_cid(hw, &cid);
    if (!ok)
    {
        sec_kv(s, ST_NONE, "eMMC CID", "present (unrecognised layout)");
        return;
    }
    sec_kv(s, ST_NONE, "eMMC vendor", "%s (MID %02X, OID %02X)", dm_mmc_vendor(cid.mid), cid.mid, cid.oid);
    sec_kv(s, ST_NONE, "eMMC product", "%s rev %u.%u", cid.pnm, cid.prv >> 4, cid.prv & 15);
    sec_kv(s, ST_NONE, "eMMC made", "%02d/%04d", cid.month, cid.year);
    if (privacy)
        sec_kv(s, ST_NONE, "eMMC serial", "(hidden)");
    else
        sec_kv(s, ST_NONE, "eMMC serial", "%08lX", (unsigned long)cid.psn);
}

bool dm_sd_cid_decode(const uint8_t be[16], dm_sd_cid *o)
{
    // SD CID: MID[127:120] OID[119:104] PNM[103:64] PRV[63:56] PSN[55:24]
    // reserved[23:20] MDT[19:8] (year offset 2000, month) CRC[7:1]
    memset(o, 0, sizeof(*o));
    o->mid = be[0];
    o->oid[0] = (char)be[1];
    o->oid[1] = (char)be[2];
    memcpy(o->pnm, be + 3, 5);
    o->prv = be[8];
    o->psn = dm_rd32be(be + 9);
    uint16_t mdt = (uint16_t)(((be[13] & 0x0F) << 8) | be[14]);
    o->year = 2000 + (mdt >> 4);
    o->month = mdt & 0xF;
    bool printable = true;
    for (int i = 0; i < 5; i++)
    {
        uint8_t ch = (uint8_t)o->pnm[i];
        if (ch < 0x20 || ch > 0x7E)
        {
            printable = false;
            o->pnm[i] = '?';
        }
    }
    for (int i = 0; i < 2; i++)
        if ((uint8_t)o->oid[i] < 0x20 || (uint8_t)o->oid[i] > 0x7E)
            o->oid[i] = '?';
    o->valid = printable && o->month >= 1 && o->month <= 12 && o->year <= 2099;
    return o->valid;
}

const char *dm_sd_vendor(uint8_t mid)
{
    switch (mid)
    {
        case 0x01:
            return "Panasonic";
        case 0x02:
            return "Toshiba/Kioxia";
        case 0x03:
            return "SanDisk";
        case 0x1B:
            return "Samsung";
        case 0x1D:
            return "ADATA";
        case 0x27:
            return "Phison";
        case 0x28:
            return "Lexar";
        case 0x31:
            return "Silicon Power";
        case 0x41:
            return "Kingston";
        case 0x74:
            return "Transcend";
        case 0x76:
            return "Patriot";
        case 0x82:
            return "Sony";
        default:
            return N_("unknown/unbranded");
    }
}

void dm_sdcard_describe(const dm_hwinfo *hw, dm_section *s, bool privacy)
{
    const dm_arm7_info *a7 = &hw->a7;
    if (!a7->sd_cid_ok)
        return;
    dm_sd_cid cid;
    if (!dm_sd_cid_decode(a7->sd_cid, &cid))
    {
        sec_kv(s, ST_NONE, "SD card CID", "present (unrecognised layout)");
        return;
    }
    sec_kv(s, ST_NONE, "SD vendor", "%s (MID %02X, OEM \"%s\")", dm_sd_vendor(cid.mid), cid.mid, cid.oid);
    sec_kv(s, ST_NONE, "SD product", "%s rev %u.%u", cid.pnm, cid.prv >> 4, cid.prv & 15);
    sec_kv(s, ST_NONE, "SD made", "%02d/%04d", cid.month, cid.year);
    if (privacy)
        sec_kv(s, ST_NONE, "SD serial", "(hidden)");
    else
        sec_kv(s, ST_NONE, "SD serial", "%08lX", (unsigned long)cid.psn);
    if (cid.mid == 0x00 || cid.mid == 0xFF)
        sec_note(s, "No manufacturer ID: typical of unbranded or counterfeit cards.");
}

void dm_sdcard_privacy(const dm_hwinfo *hw, dm_section *s, bool privacy)
{
    dm_sd_cid cid;
    if (!hw->a7.sd_cid_ok || !dm_sd_cid_decode(hw->a7.sd_cid, &cid))
        return;
    if (privacy)
        sec_set_kv(s, "SD serial", "(hidden)");
    else
        sec_set_kv(s, "SD serial", "%08lX", (unsigned long)cid.psn);
}

void dm_console_describe(const dm_hwinfo *hw, const dm_console *c, dm_section *s, bool privacy)
{
    (void)privacy;
    const dm_arm7_info *a7 = &hw->a7;
    sec_kv(s, ST_NONE, "Running in", "%s mode", hw->dsi_mode ? "DSi (TWL)" : "DS (NTR)");
    if (c->dsi_family && !hw->dsi_mode)
        sec_note(s, "DSi-only checks need DSi mode.");
    if (c->emulator[0])
        sec_kv(s, ST_NONE, "Emulator", "%s detected", c->emulator);
    sec_kv(s, ST_NONE, "Unit type", "%s", c->dsi_family ? (c->dev_unit ? "development" : "retail") : "retail");
    sec_kv(s, ST_NONE, "ARM9 CPU", "ARM946E-S @ %d MHz", c->cpu_mhz);
    sec_kv(s, ST_NONE, "ARM7 CPU", "ARM7TDMI @ 33 MHz");
    sec_kv(s, ST_NONE, "Main RAM", "%d MB", c->ram_mb);
    sec_kv(s, ST_NONE, "VRAM", "656 KB (A-I banks)");
    sec_kv(s, ST_NONE, "Shared WRAM", "32 KB%s", hw->dsi_mode ? " + 768 KB NWRAM" : "");
    sec_kv(s, ST_NONE, "Screens", "2x 256x192, 18-bit, %d BL levels", c->backlight_levels);
    if (hw->arm7_ok)
        sec_kv(s, ST_NONE, "W_ID", "%04X (%s)", a7->wifi_id,
               a7->wifi_id == 0x1440 ? "DS Wi-Fi chip" : (a7->wifi_id == 0xC340 ? "Lite/DSi chip" : "unknown"));
    else
        sec_kv(s, ST_NONE, "ARM7 link", "no reply (limited info)");
    if (a7->fw_ok)
    {
        unsigned kb;
        const char *chip = dm_fw_chip(a7->jedec, &kb);
        if (kb)
            sec_kv(s, ST_NONE, "Flash JEDEC", "%06lX (%s, %u KB)", (unsigned long)a7->jedec, chip, kb);
        else
            sec_kv(s, ST_NONE, "Flash JEDEC", "%06lX (%s)", (unsigned long)a7->jedec, chip);
        sec_kv(s, ST_NONE, "Flash status", "%02X (%s%s)", a7->fw_status, (a7->fw_status & 1) ? "busy" : "idle",
               (a7->fw_status & 2) ? ", write-enabled" : "");
    }
    if (a7->consoleid_ok)
        sec_kv(s, ST_NONE, "Console ID", "present (hidden for privacy)");
    if (hw->emulator_id[0])
        sec_kv(s, ST_NONE, "Emulator ID", "%s", hw->emulator_id);
    sec_kv(s, ST_NONE, "POWCNT1", "%04X", hw->powcnt1);
    sec_kv(s, ST_NONE, "EXMEMCNT", "%04X (slot-2 %s, slot-1 %s)", hw->exmemcnt, (hw->exmemcnt & 0x80) ? "ARM7" : "ARM9",
           (hw->exmemcnt & 0x800) ? "ARM7" : "ARM9");
}
