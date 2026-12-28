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

// A DSi or 3DS, or one of the older consoles? Facts from GBATEK and GodMode9i:
// register 5 of the power chip reads 0 only on the newer ones, the first DS has
// 1440h as the ID of its Wi-Fi, and a DSi has 57h as the console byte in its
// firmware.
static bool is_dsi_family(const dm_hwinfo *hw, const dm_fw_info *fw)
{
    const dm_arm7_info *a7 = &hw->a7;
    if (hw->dsi_mode || (fw->valid && fw->console_type == 0x57))
        return true;
    if (fw->valid && fw->generated_by_emulator) // melonDS has no copy of register 4 in register 5, as a DS has
        return false;
    const bool has_id = a7->wifi_id != 0x0000 && a7->wifi_id != 0xFFFF;
    return hw->arm7_ok && a7->pm_ok && has_id && a7->wifi_id != 0x1440 && a7->pm[5] == 0;
}

static dm_model newer_model(const dm_hwinfo *hw, const dm_fw_info *fw, bool is_3ds)
{
    if (is_3ds)
        return DM_MODEL_3DS;
    // In DS mode its Wi-Fi board tells: a 3DS has another one.
    const bool dsi_board = fw->valid && fw->dsi_family_fw && (fw->wifi_board == 1 || fw->wifi_board == 2);
    return hw->dsi_mode || dsi_board ? DM_MODEL_DSI : DM_MODEL_DSI_FAMILY;
}

// The firmware's console byte, for when the ARM7 did not answer.
static dm_model model_from_firmware(const dm_fw_info *fw)
{
    switch (fw->console_type)
    {
        case 0xFF:
        case 0x00:
            return DM_MODEL_DS;
        case 0x20:
        case 0x35:
        case 0x01:
            return DM_MODEL_DS_LITE;
        case 0x43:
            return DM_MODEL_IQUE_DS;
        case 0x63:
            return DM_MODEL_IQUE_LITE;
        default:
            return DM_MODEL_UNKNOWN;
    }
}

static dm_model older_model(const dm_hwinfo *hw, const dm_fw_info *fw)
{
    if (hw->arm7_ok && hw->a7.wifi_id == 0x1440)
        return fw->valid && fw->console_type == 0x43 ? DM_MODEL_IQUE_DS : DM_MODEL_DS;
    if (hw->arm7_ok && hw->a7.wifi_id == 0xC340)
        return fw->valid && fw->console_type == 0x63 ? DM_MODEL_IQUE_LITE : DM_MODEL_DS_LITE;
    return fw->valid ? model_from_firmware(fw) : DM_MODEL_UNKNOWN;
}

static void set_names(dm_console *c)
{
    static const char *shorts[] = { "?", "DS", "DS Lite", "iQue DS", "iQue Lite", "DSi", "3DS", "DSi/3DS" };
    const bool late = c->model == DM_MODEL_DS && c->cpu20;
    dm_strlcpy(c->name, late ? "Nintendo DS (late model)" : dm_model_name(c->model), sizeof(c->name));
    dm_strlcpy(c->short_name, shorts[c->model], sizeof(c->short_name));
}

static void set_memory(const dm_hwinfo *hw, dm_console *c)
{
    // A DSi has 16 MB, a 3DS and a DSi for developers 32 MB. SCFG alone does not tell this reliably.
    c->ram_mb = !hw->dsi_mode ? 4 : c->is_3ds || c->dev_unit ? 32 : 16;
    if (hw->ram_bytes)
        c->ram_mb = (int)(hw->ram_bytes >> 20);
    c->cpu_mhz = hw->dsi_mode && (hw->scfg_clk9 & 1) ? 134 : 67;
}

static void set_features(const dm_hwinfo *hw, dm_console *c)
{
    c->has_nand = hw->dsi_mode && hw->nand_ok && !hw->nand_ncsd;
    c->has_sd = hw->dsi_mode;
    c->has_cameras = hw->dsi_mode && (hw->scfg_ext9 & (1u << 17)) != 0;
    c->has_bptwl = hw->dsi_mode;
    c->has_wpa = hw->dsi_mode;
    c->battery_levels = hw->dsi_mode;
    if (c->dsi_family)
        c->backlight_levels = 5;
    else if (c->model == DM_MODEL_DS_LITE || c->model == DM_MODEL_IQUE_LITE || c->cpu20)
        c->backlight_levels = 4;
    else
        c->backlight_levels = 2;
}

void dm_console_identify(const dm_hwinfo *hw, const dm_fw_info *fw, dm_console *c)
{
    static const dm_fw_info none;
    if (!fw)
        fw = &none;
    const dm_arm7_info *a7 = &hw->a7;
    memset(c, 0, sizeof(*c));
    c->dsi_mode = hw->dsi_mode;
    c->dsi_family = is_dsi_family(hw, fw);
    c->is_3ds = c->dsi_family && (hw->nand_ncsd || dm_fw_is_3ds(fw));
    c->model = c->dsi_family ? newer_model(hw, fw, c->is_3ds) : older_model(hw, fw);
    c->cpu20 = !c->dsi_family && hw->arm7_ok && a7->wifi_id == 0x1440 && a7->pm_ok && (a7->pm[4] & 0xF0) == 0x40;
    c->dev_unit = c->dsi_family && a7->scfg_ok && (a7->scfg_op & 3) != 0; // SCFG_OP, bits 0 and 1
    c->retail = !c->dev_unit;
    set_names(c);
    set_memory(hw, c);
    set_features(hw, c);
    if (fw->generated_by_emulator)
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
