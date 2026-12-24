// DS Medic - which model this is, which motherboard it has and when it was made.
// SPDX-License-Identifier: MIT
//
// The board's name is only printed on the board. A program can go by the
// chips that are soldered to it:
//
//  - DSi: the version of the main chip (dm_dsi_chip_version). "CPU TWL" is on
//    C/TWL-CPU-01, "CPU TWL A" on C/TWL-CPU-10 and on the XL's C/UTL-CPU-01.
//    https://dsibrew.org/wiki/Hardware
//  - The Wi-Fi card says nothing about the board: it is a part of its own, and
//    both kinds were built in at the same time.
//    https://dsibrew.org/wiki/WiFi_Module
//  - DSi or DSi XL: the first letter of the serial number, or the version of
//    the power chip.
//    https://problemkaputt.de/gbatek-dsi-i2c-device-4ah-bptwl-chip.htm
//  - DS: the last boards, C/NTR-CPU-20, have the DS Lite's power chip.
//    https://github.com/DS-Homebrew/GodMode9i (consoleDetection.h)
//  - DS Lite: C/USG-CPU-01 and C/USG-CPU-10 are all but the same.
//    https://bitbuilt.net/forums/threads/ds-fat-ds-lite-dsi-pcb-scan-and-schematic.6184/
//
// SOURCES.md says how this was checked, and with how many consoles.
#include "board.h"
#include "lang.h"

#include <stdio.h>

#define SET(field, text) dm_strlcpy(o->field, (text), sizeof(o->field))

const char *dm_sureness_name(dm_sureness s)
{
    static const char *const k_names[] = { "Not known", "Best guess", "Likely" };
    return k_names[s];
}

// Month of the NAND chip as year * 12 + month (1 to 12), 0 when it is not known.
static int nand_month(const dm_hwinfo *hw)
{
    dm_mmc_cid cid;
    if (!hw->dsi_mode || !dm_emmc_cid(hw, &cid) || cid.month < 1 || cid.month > 12 || cid.year < 2007 ||
        cid.year > 2015)
        return 0;
    return cid.year * 12 + cid.month;
}

static void set_month(char out[8], int month)
{
    snprintf(out, 8, "%04u-%02u", (unsigned)((month - 1) / 12) % 10000, (unsigned)((month - 1) % 12) + 1);
}

// The small DSi: C/TWL-CPU-01 or C/TWL-CPU-10.
static void small_dsi(const dm_console *c, const dm_hwinfo *hw, dm_board_info *o)
{
    if (hw->a7.chip_version)
    {
        bool first = hw->a7.chip_version == 1;
        SET(board, first ? "C/TWL-CPU-01" : "C/TWL-CPU-10");
        SET(why, first ? "This DSi has the first version of the main chip, which goes with this board."
                       : "This DSi has the second version of the main chip, which goes with this board.");
        o->sure = DM_SURE_LIKELY;
        return;
    }
    // Of the consoles in the public list, all with a NAND chip up to May 2009
    // have the first main chip, and all from October 2009 on the second.
    int month = nand_month(hw);
    if (month && (month <= 2009 * 12 + 5 || month >= 2009 * 12 + 10))
    {
        char when[8];
        set_month(when, month);
        SET(board, month <= 2009 * 12 + 5 ? "C/TWL-CPU-01" : "C/TWL-CPU-10");
        phrase(o->why, sizeof(o->why),
               "The main chip could not be read. The NAND chip is from %s, when DSi consoles had this board.", when);
        o->sure = DM_SURE_GUESS;
        return;
    }
    SET(board, "C/TWL-CPU-01 or C/TWL-CPU-10");
    SET(why, c->dsi_mode ? "The main chip could not be read, and it tells the two boards apart."
                         : "The main chip tells the two boards apart, but it can only be read in DSi mode.");
}

static void guess_dsi(const dm_console *c, const dm_fw_info *fw, const dm_hwinfo *hw, const char *serial,
                      dm_board_info *o)
{
    if (fw && fw->valid && fw->dsi_family_fw && (fw->wifi_board == 1 || fw->wifi_board == 2))
        SET(wifi, fw->wifi_board == 1 ? "DWM-W015" : "DWM-W024 or J27H020");
    if (hw->a7.chip_version)
        SET(chip, hw->a7.chip_version == 1 ? "CPU TWL" : "CPU TWL A");

    // Serial numbers (3dbrew, "Serials"): T DSi, W DSi XL, and V and D for test units of the two.
    uint8_t power = hw->dsi_mode && hw->a7.bptwl_ok ? hw->a7.bptwl[0] : 0;
    bool known = serial && serial[0];
    bool xl = known ? serial[0] == 'W' || serial[0] == 'D' : power == 0xB7 || power == 0xBB;
    bool small = known ? serial[0] == 'T' || serial[0] == 'V' : power == 0x33;
    if (xl)
    {
        SET(model, "Nintendo DSi XL");
        SET(short_name, "DSi XL");
        SET(model_no, "UTL-001");
        SET(board, "C/UTL-CPU-01");
        SET(why, "No other board of the DSi XL is known.");
        o->sure = DM_SURE_LIKELY;
        o->model_sure = o->xl = true;
    }
    else if (small)
    {
        SET(model, "Nintendo DSi");
        SET(short_name, "DSi");
        SET(model_no, "TWL-001");
        o->model_sure = true;
        small_dsi(c, hw, o);
    }
    else
    {
        SET(board, "not known");
        SET(why, c->dsi_mode ? "Neither the serial number nor the power chip could be read."
                             : "In DS mode a DSi does not show whether it is an XL, or which board it has.");
    }
}

static void guess_3ds(const dm_fw_info *fw, const char *serial, dm_board_info *o)
{
    static const struct
    {
        char letter;
        const char *model, *short_name, *model_no;
    } k_3ds[] = {
        { 'C', "Nintendo 3DS", "3DS", "CTR-001" },
        { 'S', "Nintendo 3DS XL", "3DS XL", "SPR-001" },
        { 'A', "Nintendo 2DS", "2DS", "FTR-001" },
        { 'Y', "New Nintendo 3DS", "New 3DS", "KTR-001" },
        { 'Q', "New Nintendo 3DS XL", "New 3DS XL", "RED-001" },
        { 'N', "New Nintendo 2DS XL", "New 2DS XL", "JAN-001" },
    };
    if (fw && fw->valid && fw->dsi_family_fw && fw->wifi_board == 3)
        SET(wifi, "DWM-W028");
    for (size_t i = 0; i < DM_ARRAY_LEN(k_3ds); i++)
    {
        if (!serial || serial[0] != k_3ds[i].letter)
            continue;
        SET(model, k_3ds[i].model);
        SET(short_name, k_3ds[i].short_name);
        SET(model_no, k_3ds[i].model_no);
        o->model_guess = true;
    }
    SET(board, "not known");
    SET(why, "In DSi mode a 3DS does not show which board it has.");
}

static void guess_ds(const dm_console *c, const dm_hwinfo *hw, dm_board_info *o)
{
    if (c->model == DM_MODEL_DS_LITE)
    {
        SET(model_no, "USG-001");
        SET(board, "C/USG-CPU-01 or C/USG-CPU-10");
        SET(why, "The two boards are almost the same, and a program cannot tell them apart.");
        o->sure = DM_SURE_LIKELY;
    }
    else if (c->model == DM_MODEL_DS && hw->arm7_ok && hw->a7.pm_ok)
    {
        SET(model_no, "NTR-001");
        SET(board, c->cpu20 ? "C/NTR-CPU-20" : "older than C/NTR-CPU-20");
        SET(why, c->cpu20 ? "This DS has the DS Lite's power chip, as only its last boards do."
                          : "This DS has the first power chip. Only its last boards have the DS Lite's.");
        o->sure = DM_SURE_LIKELY;
    }
    else
        SET(board, "not known");
}

static void set_made(const dm_fw_info *fw, const dm_hwinfo *hw, const char *made, dm_board_info *o)
{
    char when[8];
    int month = nand_month(hw);
    if (made && made[0])
        phrase(o->made, sizeof(o->made), "%s (factory log)", made);
    else if (month)
    {
        set_month(when, month);
        phrase(o->made, sizeof(o->made), "after %s (NAND chip)", when);
    }
    else if (fw && fw->valid && fw->build_valid && !fw->dsi_family_fw && !fw->flashme && !fw->generated_by_emulator)
    {
        // A DS cannot update its firmware, so it was built after that.
        unsigned mon = dm_bcd2bin(fw->build[3]), year = 2000 + dm_bcd2bin(fw->build[4]);
        if (mon < 1 || mon > 12)
            return;
        set_month(when, (int)(year * 12 + mon));
        phrase(o->made, sizeof(o->made), "after %s (firmware)", when);
    }
}

void dm_board_guess(const dm_console *c, const dm_fw_info *fw, const dm_hwinfo *hw, const char *serial,
                    const char *made, dm_board_info *o)
{
    memset(o, 0, sizeof(*o));
    SET(model, c->name);
    SET(short_name, c->short_name);
    if (c->emulator[0])
    {
        SET(board, "none: emulator");
        return;
    }
    if (c->is_3ds)
        guess_3ds(fw, serial, o);
    else if (c->dsi_family)
        guess_dsi(c, fw, hw, serial, o);
    else
        guess_ds(c, hw, o);
    if (!c->is_3ds) // a 3DS has a log of that name too, but what it says was not looked at
        set_made(fw, hw, made, o);
}

void dm_console_refine(dm_console *c, const dm_board_info *b)
{
    if (!b->model_sure)
        return;
    dm_strlcpy(c->name, b->model, sizeof(c->name));
    dm_strlcpy(c->short_name, b->short_name, sizeof(c->short_name));
}

void dm_board_describe(const dm_board_info *b, dm_section *s)
{
    sec_kv(s, ST_NONE, "Model", b->model_guess ? "%s (best guess)" : "%s", b->model);
    if (b->model_no[0])
        sec_kv(s, ST_NONE, "Model number", "%s", b->model_no);
    sec_kv(s, ST_NONE, "Motherboard", "%s", b->board);
    if (b->why[0])
        sec_kv(s, ST_NONE, "How sure", "%s", dm_sureness_name(b->sure));
    if (b->chip[0])
        sec_kv(s, ST_NONE, "Main chip", "%s", b->chip);
    if (b->wifi[0])
        sec_kv(s, ST_NONE, "Wi-Fi card", "%s", b->wifi);
    if (b->made[0])
        sec_kv(s, ST_NONE, "Made", "%s", b->made);
    if (b->why[0])
        sec_note(s, "%s", b->why);
    if (b->sure != DM_SURE_UNKNOWN)
        sec_note(s, "Only the name printed on the board makes it certain.");
}
