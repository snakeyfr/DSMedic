// DS Medic - which console this is: a DS, DS Lite, DSi, 3DS, or an emulator.
// SPDX-License-Identifier: MIT
#include "console.h"

#include <ctype.h>
#include <stdio.h>
#include <string.h>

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
