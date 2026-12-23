// DS Medic - motherboard revision and exact model from the console's clues.
// SPDX-License-Identifier: MIT
//
// What the guesses rest on (community documentation: GBATEK, DSiBrew, 3DBrew,
// ConsoleMods, melonDS):
//  - DSi-family firmware byte 1FDh names the Wi-Fi module: 1 = DWM-W015
//    (Atheros AR6002 + Mitsumi MM3218), 2 = DWM-W024 (Atheros AR6013; also
//    made by Foxconn as J27H020), 3 = DWM-W028 (3DS family).
//  - The small DSi (TWL-001) has two boards. C/TWL-CPU-01, the launch board
//    (2008 to early 2009), has the first main chip ("CPU TWL") and the
//    DWM-W015. C/TWL-CPU-10, "RevA" (late 2009 and after), has the revised
//    chip ("CPU TWL A") and the DWM-W024. Speed and memory are the same.
//  - The DSi XL (UTL-001) has one board, C/UTL-CPU-01, with no revisions:
//    "CPU TWL A" and the DWM-W024, like C/TWL-CPU-10.
//  - NAND chips on C/TWL-CPU-01 boards were seen up to spring 2009, and US
//    serials of C/TWL-CPU-10 consoles from about TW435 (DSiBrew: a few
//    consoles only, so these are clues and never decide against the module).
//  - DSi serial numbers start with T (DSi), V (DSi test unit) or W (DSi XL /
//    LL). 3DS-family serials start with C (3DS), S (3DS XL), A (2DS),
//    Y (New 3DS), Q (New 3DS XL) or N (New 2DS XL).
//  - The DS Lite boards C/USG-CPU-01 and C/USG-CPU-10 differ only in small
//    layout details: software cannot tell them apart.
//  - The last original DS (NTR-001) units use the DS Lite's power chip, which
//    adds backlight levels (power management register 4).
// No software can read the name printed on a board, so every answer carries
// how sure it is, and the clues behind it are listed.
#include "board.h"
#include "lang.h"

#include <stdarg.h>
#include <stdio.h>

const char *dm_sureness_name(dm_sureness s)
{
    switch (s)
    {
        case DM_SURE_YES:
            return "Sure";
        case DM_SURE_LIKELY:
            return "Likely";
        case DM_SURE_GUESS:
            return "Best guess";
        default:
            return "Not known";
    }
}

#if defined(__GNUC__)
__attribute__((format(printf, 2, 3)))
#endif
static void clue(dm_board_info *o, const char *fmt, ...)
{
    if (o->nclues >= DM_BOARD_CLUES)
        return;
    va_list ap;
    va_start(ap, fmt);
    vphrase(o->clue[o->nclues], sizeof(o->clue[0]), fmt, ap);
    va_end(ap);
    o->nclues++;
}

#define SET(field, text) dm_strlcpy(o->field, (text), sizeof(o->field))

static const char *const k_mon[13] = { "?",   "Jan", "Feb", "Mar", "Apr", "May", "Jun",
                                       "Jul", "Aug", "Sep", "Oct", "Nov", "Dec" };

// The firmware's build date: the console was made after it.
static void fw_date_clue(dm_board_info *o, const dm_fw_info *fw)
{
    if (!fw || !fw->valid || fw->generated_by_emulator || !fw->build_valid || fw->flashme)
        return;
    int mon = (int)dm_bcd2bin(fw->build[3]);
    int year = 2000 + (int)dm_bcd2bin(fw->build[4]);
    if (mon < 1 || mon > 12)
        return;
    if (fw->version[0] && strncmp(fw->version, "Unknown", 7) != 0)
        clue(o, "Firmware %s from %s %d: made after that", fw->version, k_mon[mon], year);
    else
        clue(o, "Firmware from %s %d: made after that", k_mon[mon], year);
}

// Months since year 0 of the NAND chip's date, 0 when it is not known.
static int nand_month(const dm_hwinfo *hw)
{
    dm_mmc_cid cid;
    if (!hw || !hw->dsi_mode || !dm_emmc_cid(hw, &cid) || cid.month < 1 || cid.month > 12 || cid.year < 2006 ||
        cid.year > 2016)
        return 0;
    return cid.year * 12 + cid.month;
}

// The NAND chip's date: the board was put together soon after.
static void nand_clue(dm_board_info *o, const dm_hwinfo *hw)
{
    dm_mmc_cid cid;
    if (nand_month(hw) && dm_emmc_cid(hw, &cid))
        clue(o, "NAND chip (%s) made %s %d: the board is from then", dm_mmc_vendor(cid.mid), k_mon[cid.month],
             cid.year);
}

// The boards of the DSi and DSi XL.
typedef struct
{
    const char *board, *note, *made, *chip, *parts;
} dsi_board;

static const dsi_board k_twl01 = {
    "C/TWL-CPU-01", "1st of 2: the launch board", "2008 to early 2009", "CPU TWL",
    "an early power chip, the Mitsumi MM3317A",
};
static const dsi_board k_twl10 = {
    "C/TWL-CPU-10", "2nd of 2: RevA", "late 2009 and after", "CPU TWL A",
    "a power chip from TI or NEC",
};
static const dsi_board k_utl01 = {
    "C/UTL-CPU-01", "none: the only XL board", "late 2009 and after", "CPU TWL A",
    "the same generation of chips as the DSi's RevA board",
};

static void set_board(dm_board_info *o, const dsi_board *b)
{
    SET(board, b->board);
    SET(board_note, b->note);
    SET(made, b->made);
    SET(chip, b->chip);
    SET(parts, b->parts);
}

// NAND chips up to here fit the first board, from there on the revised one;
// the months between fit either.
#define FIRST_BOARD_UNTIL (2009 * 12 + 6)
#define REVISED_BOARD_FROM (2009 * 12 + 9)

// A US serial number from the range seen on C/TWL-CPU-10 consoles.
static bool us_late_serial(const char *s)
{
    if (!s || (s[0] != 'T' && s[0] != 't') || (s[1] != 'W' && s[1] != 'w'))
        return false;
    int v = 0;
    for (int i = 2; i < 5; i++)
    {
        if (s[i] < '0' || s[i] > '9')
            return false;
        v = v * 10 + (s[i] - '0');
    }
    return v >= 435;
}

// Which of the small DSi's two boards: the Wi-Fi module decides, the NAND
// chip's date checks it (or decides when the module is not known).
static void guess_small_dsi(uint8_t wb, const dm_hwinfo *hw, const char *serial, dm_board_info *o)
{
    int when = nand_month(hw);
    bool early = when && when <= FIRST_BOARD_UNTIL, late = when >= REVISED_BOARD_FROM;
    bool us_late = us_late_serial(serial);
    if (wb == 1 || wb == 2)
    {
        set_board(o, wb == 1 ? &k_twl01 : &k_twl10);
        o->sure = DM_SURE_LIKELY;
        if (wb == 2 && us_late)
            clue(o, "US serial TW435 or later: seen on the revised board");
        nand_clue(o, hw);
        if (wb == 1 ? late : early)
        {
            o->sure = DM_SURE_GUESS;
            clue(o, "Odd: that date fits the %s board, so a part may have been replaced",
                 wb == 1 ? "revised" : "first");
        }
        return;
    }
    nand_clue(o, hw);
    if (early || late || us_late)
    {
        set_board(o, early ? &k_twl01 : &k_twl10);
        o->sure = DM_SURE_GUESS;
        if (early || late)
            clue(o, "Boards from %s are usually the %s one", early ? "before mid 2009" : "late 2009 on",
                 early ? "first" : "revised");
        else
            clue(o, "US serial TW435 or later: seen on the revised board");
        return;
    }
    SET(board, "C/TWL-CPU-01 or -10");
    SET(board_note, "1st or 2nd of 2: not sure");
    o->sure = DM_SURE_UNKNOWN;
}

static void guess_dsi(const dm_console *c, const dm_fw_info *fw, const dm_hwinfo *hw, const char *serial,
                      dm_board_info *o)
{
    bool fw_ok = fw && fw->valid && !fw->generated_by_emulator;
    uint8_t wb = (fw_ok && fw->dsi_family_fw) ? fw->wifi_board : 0xFF;
    char s0 = (serial && serial[0]) ? serial[0] : 0;
    if (s0 >= 'a' && s0 <= 'z')
        s0 = (char)(s0 - 'a' + 'A');

    bool is_xl = false, is_dsi = false;
    switch (s0)
    {
        case 'T':
            is_dsi = true;
            clue(o, "Serial starts with T: a DSi (a DSi XL's starts with W)");
            break;
        case 'V':
            is_dsi = true;
            clue(o, "Serial starts with V: a DSi made for testing");
            break;
        case 'W':
            is_xl = true;
            clue(o, "Serial starts with W: a DSi XL");
            break;
        case 0:
            clue(o, "%s", c->dsi_mode ? "No serial number: the NAND could not be read"
                                      : "The serial number needs DSi mode");
            break;
        default:
            clue(o, "Serial starts with %c: not a known DSi letter", s0);
            break;
    }

    switch (wb)
    {
        case 1:
            SET(wifi, "DWM-W015 (AR6002 + MM3218)");
            clue(o, "Wi-Fi module byte 01: the first DSi module (DWM-W015)");
            break;
        case 2:
            SET(wifi, "DWM-W024 or J27H020 (AR6013)");
            clue(o, "Wi-Fi module byte 02: the later module (DWM-W024)");
            break;
        default:
            SET(wifi, "unknown");
            if (fw_ok && fw->dsi_family_fw)
                clue(o, "Wi-Fi module byte %02X: not a known module", wb);
            else
                clue(o, "No Wi-Fi module byte: the firmware was not readable");
            break;
    }

    if (is_xl)
    {
        SET(model, "Nintendo DSi XL");
        SET(short_name, "DSi XL");
        SET(model_no, "UTL-001");
        set_board(o, &k_utl01);
        // one board only, so the serial number settles it
        o->sure = wb == 2 ? DM_SURE_YES : wb == 1 ? DM_SURE_GUESS : DM_SURE_LIKELY;
        o->model_sure = true;
        o->xl = true;
        if (wb == 1)
            clue(o, "Odd: DSi XLs came with the DWM-W024 module");
        nand_clue(o, hw);
    }
    else if (is_dsi || wb == 1)
    {
        SET(model, s0 == 'V' ? "Nintendo DSi (test unit)" : "Nintendo DSi");
        SET(short_name, "DSi");
        SET(model_no, "TWL-001");
        o->model_sure = true;
        if (wb == 1 && !is_dsi)
            clue(o, "Only the first DSi board had the DWM-W015: not an XL");
        guess_small_dsi(wb, hw, serial, o);
    }
    else if (wb == 2)
    {
        SET(board, "C/TWL-CPU-10 or C/UTL-CPU-01");
        SET(board_note, "the DSi's RevA board or the DSi XL's");
        SET(made, k_twl10.made);
        SET(chip, k_twl10.chip);
        o->sure = DM_SURE_GUESS;
        clue(o, "The serial number would tell a DSi from a DSi XL");
        nand_clue(o, hw);
    }
    else
    {
        SET(board, "unknown");
        o->sure = DM_SURE_UNKNOWN;
        nand_clue(o, hw);
    }
}

static void guess_3ds(const dm_console *c, const dm_fw_info *fw, const char *serial, dm_board_info *o)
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
    (void)c;
    bool fw_ok = fw && fw->valid && !fw->generated_by_emulator;
    if (fw_ok && fw->dsi_family_fw && fw->wifi_board == 3)
    {
        SET(wifi, "DWM-W028 (AR6014)");
        clue(o, "Wi-Fi module byte 03: a 3DS-family module (DWM-W028)");
    }
    char s0 = (serial && serial[0]) ? serial[0] : 0;
    for (size_t i = 0; i < DM_ARRAY_LEN(k_3ds); i++)
    {
        if (s0 && s0 == k_3ds[i].letter)
        {
            // The DSi-mode copy of the serial is not known to match the label
            // on every 3DS model: a best guess only, the console name stays.
            SET(model, k_3ds[i].model);
            SET(short_name, k_3ds[i].short_name);
            SET(model_no, k_3ds[i].model_no);
            o->model_guess = true;
            clue(o, "Serial starts with %c: a %s?", s0, k_3ds[i].model);
            break;
        }
    }
    SET(board, "3DS-family board");
    SET(board_note, "DSi mode cannot see which one");
    o->sure = DM_SURE_UNKNOWN;
}

static void guess_ds(const dm_console *c, const dm_fw_info *fw, const dm_hwinfo *hw, dm_board_info *o)
{
    bool ique = c->model == DM_MODEL_IQUE_DS || c->model == DM_MODEL_IQUE_LITE;
    bool lite = c->model == DM_MODEL_DS_LITE || c->model == DM_MODEL_IQUE_LITE;
    const dm_arm7_info *a7 = &hw->a7;
    if (hw->arm7_ok && a7->wifi_id == 0x1440)
        clue(o, "Wi-Fi chip ID 1440: the original DS chip");
    else if (hw->arm7_ok && a7->wifi_id == 0xC340)
        clue(o, "Wi-Fi chip ID C340: the DS Lite chip");
    if (lite)
    {
        SET(model_no, ique ? "" : "USG-001");
        if (ique)
        {
            SET(board, "iQue DS Lite board");
            SET(board_note, "revision names not known");
            o->sure = DM_SURE_UNKNOWN;
        }
        else
        {
            SET(board, "C/USG-CPU-01 or -10");
            SET(board_note, "either one: they work the same");
            o->sure = DM_SURE_LIKELY;
            clue(o, "The two DS Lite boards differ only in tiny layout details");
        }
    }
    else
    {
        SET(model_no, ique ? "" : "NTR-001");
        if (!hw->arm7_ok || !a7->pm_ok)
        {
            SET(board, ique ? "iQue DS board" : "NTR-001 board");
            SET(board_note, "early or late: power chip not readable");
            o->sure = DM_SURE_UNKNOWN;
        }
        else if (c->cpu20)
        {
            SET(board, ique ? "Late iQue DS board" : "Late NTR-001 board");
            SET(board_note, "late DS with the DS Lite power chip");
            o->sure = DM_SURE_LIKELY;
            clue(o, "Power chip has brightness levels: only late DS units do");
        }
        else
        {
            SET(board, ique ? "Early iQue DS board" : "Early NTR-001 board");
            SET(board_note, "first power chip: backlight on/off");
            o->sure = DM_SURE_LIKELY;
            clue(o, "Power chip has no brightness levels: an earlier DS");
        }
    }
    fw_date_clue(o, fw);
}

void dm_board_guess(const dm_console *c, const dm_fw_info *fw, const dm_hwinfo *hw, const char *serial,
                    dm_board_info *o)
{
    memset(o, 0, sizeof(*o));
    SET(model, c->name);
    SET(short_name, c->short_name);
    if (c->emulator[0])
    {
        SET(board, "none: emulator");
        SET(board_note, c->emulator);
        o->sure = DM_SURE_YES;
        clue(o, "%s found: there is no real board", c->emulator);
        return;
    }
    if (c->is_3ds)
        guess_3ds(c, fw, serial, o);
    else if (c->dsi_family)
        guess_dsi(c, fw, hw, serial, o);
    else if (c->model != DM_MODEL_UNKNOWN)
        guess_ds(c, fw, hw, o);
    else
    {
        SET(board, "unknown");
        o->sure = DM_SURE_UNKNOWN;
    }
}

void dm_console_refine(dm_console *c, const dm_board_info *b)
{
    if (!b->model_sure || !b->model[0])
        return;
    dm_strlcpy(c->name, b->model, sizeof(c->name));
    if (b->short_name[0])
        dm_strlcpy(c->short_name, b->short_name, sizeof(c->short_name));
}

void dm_board_describe(const dm_board_info *b, dm_section *s)
{
    sec_kv(s, ST_NONE, "Model", "%s%s", b->model, b->model_guess ? " (best guess)" : "");
    if (b->model_no[0])
        sec_kv(s, ST_NONE, "Model number", "%s", b->model_no);
    sec_kv(s, ST_NONE, "Motherboard", "%s", b->board[0] ? b->board : "unknown");
    if (b->board_note[0])
        sec_kv(s, ST_NONE, "Revision", "%s", b->board_note);
    if (b->made[0])
        sec_kv(s, ST_NONE, "Made", "%s", b->made);
    if (b->chip[0])
        sec_kv(s, ST_NONE, "Main chip", "%s", b->chip);
    if (b->wifi[0])
        sec_kv(s, ST_NONE, "Wi-Fi module", "%s", b->wifi);
    sec_kv(s, ST_NONE, "How sure", "%s", dm_sureness_name(b->sure));
    for (int i = 0; i < b->nclues; i++)
        sec_note(s, "Clue: %s", b->clue[i]);
    if (b->parts[0])
        sec_note(s, "This board usually has %s.", b->parts);
    if (!strcmp(b->model_no, "TWL-001"))
        sec_note(s, "The small DSi has two boards: C/TWL-CPU-01 (2008 to early 2009) and C/TWL-CPU-10, RevA (late "
                    "2009 and after). They have the same speed and memory. Only the first may let hacked hybrid "
                    "games use Wi-Fi (suspected by DSiBrew, not proven).");
    if (b->sure != DM_SURE_YES)
        sec_note(s, "To be certain, open the console: the board name is printed on the green board, near the "
                    "battery and the game slot.");
}
