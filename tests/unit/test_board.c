// DS Medic - motherboard revision and exact model detection.
// SPDX-License-Identifier: MIT
#include "tt.h"

#include "board.h"
#include "power.h"

static void hw_make(dm_hwinfo *hw, bool dsi, uint16_t wid, uint8_t pm4, uint8_t pm5)
{
    memset(hw, 0, sizeof(*hw));
    hw->dsi_mode = dsi;
    hw->arm7_ok = true;
    hw->a7.pm_ok = 1;
    hw->a7.wifi_id = wid;
    hw->a7.pm[4] = pm4;
    hw->a7.pm[5] = pm5;
    if (dsi)
    {
        hw->scfg9_ok = true;
        hw->scfg_ext9 = 0x8307F100;
        hw->scfg_clk9 = 0x0187;
        hw->a7.scfg_ok = 1;
        hw->nand_ok = true;
    }
}

static void fw_dsi(dm_fw_info *fw, uint8_t wifi_board)
{
    memset(fw, 0, sizeof(*fw));
    fw->valid = true;
    fw->console_type = 0x57;
    fw->dsi_family_fw = true;
    fw->wifi_version = wifi_board == 1 ? 15 : 24;
    fw->wifi_board = wifi_board;
}

static bool has_clue(const dm_board_info *b, const char *needle)
{
    for (int i = 0; i < b->nclues; i++)
        if (strstr(b->clue[i], needle))
            return true;
    return false;
}

static void test_board_dsi(void)
{
    dm_hwinfo hw;
    dm_fw_info fw;
    dm_console c;
    dm_board_info b;

    // First DSi board: serial T, Wi-Fi module DWM-W015
    hw_make(&hw, true, 0xC340, 0x00, 0x00);
    fw_dsi(&fw, 1);
    dm_console_identify(&hw, &fw, &c);
    CHECK_STR(c.name, "Nintendo DSi / DSi XL");
    dm_board_guess(&c, &fw, &hw, "TW1234567890", &b);
    CHECK_STR(b.model, "Nintendo DSi");
    CHECK_STR(b.model_no, "TWL-001");
    CHECK_STR(b.board, "C/TWL-CPU-01");
    CHECK_STR(b.wifi, "DWM-W015 (AR6002 + MM3218)");
    CHECK_EQ(b.sure, DM_SURE_LIKELY);
    CHECK(b.model_sure && !b.xl && !b.model_guess);
    CHECK(has_clue(&b, "Serial starts with T: a DSi"));
    CHECK(has_clue(&b, "Wi-Fi module byte 01"));
    dm_console_refine(&c, &b);
    CHECK_STR(c.name, "Nintendo DSi");
    CHECK_STR(c.short_name, "DSi");

    // Revised DSi board: serial T, DWM-W024
    fw_dsi(&fw, 2);
    dm_console_identify(&hw, &fw, &c);
    dm_board_guess(&c, &fw, &hw, "TW1234567890", &b);
    CHECK_STR(b.board, "C/TWL-CPU-10 or later");
    CHECK_STR(b.board_note, "the revised DSi board (RevA)");
    CHECK_EQ(b.sure, DM_SURE_LIKELY);

    // DSi XL: serial W, DWM-W024
    dm_board_guess(&c, &fw, &hw, "WW9876543210", &b);
    CHECK_STR(b.model, "Nintendo DSi XL");
    CHECK_STR(b.short_name, "DSi XL");
    CHECK_STR(b.model_no, "UTL-001");
    CHECK_STR(b.board, "C/UTL-CPU-01");
    CHECK_EQ(b.sure, DM_SURE_LIKELY);
    CHECK(b.xl && b.model_sure);
    dm_console_refine(&c, &b);
    CHECK_STR(c.name, "Nintendo DSi XL");
    CHECK_STR(c.short_name, "DSi XL");
    // the XL's bigger battery lasts longer
    CHECK_EQ(dm_nominal_runtime_min(c.short_name, 1, true), 900);
    CHECK_EQ(dm_nominal_runtime_min(c.short_name, 5, true), 270);
    CHECK_EQ(dm_nominal_runtime_min("DSi", 5, true), 210);

    // An XL serial with the first module is odd: only a guess
    fw_dsi(&fw, 1);
    dm_console_identify(&hw, &fw, &c);
    dm_board_guess(&c, &fw, &hw, "WW9876543210", &b);
    CHECK_EQ(b.sure, DM_SURE_GUESS);
    CHECK(has_clue(&b, "Odd: DSi XLs came with the DWM-W024"));

    // No serial and the later module: a DSi or an XL, the name stays
    fw_dsi(&fw, 2);
    dm_console_identify(&hw, &fw, &c);
    dm_board_guess(&c, &fw, &hw, NULL, &b);
    CHECK_STR(b.model, "Nintendo DSi / DSi XL");
    CHECK_STR(b.board, "C/TWL-CPU-10 or C/UTL-CPU-01");
    CHECK_EQ(b.sure, DM_SURE_GUESS);
    CHECK(!b.model_sure);
    CHECK(has_clue(&b, "No serial number: the NAND could not be read"));
    dm_console_refine(&c, &b);
    CHECK_STR(c.name, "Nintendo DSi / DSi XL");

    // DS mode: no serial, but the first module only came in the DSi
    hw_make(&hw, false, 0xC340, 0x00, 0x00);
    fw_dsi(&fw, 1);
    dm_console_identify(&hw, &fw, &c);
    CHECK_EQ(c.model, DM_MODEL_DSI_FAMILY);
    dm_board_guess(&c, &fw, &hw, NULL, &b);
    CHECK_STR(b.model, "Nintendo DSi");
    CHECK_STR(b.board, "C/TWL-CPU-01");
    CHECK(has_clue(&b, "The serial number needs DSi mode"));
    CHECK(has_clue(&b, "Only the first DSi board had the DWM-W015: not an XL"));

    // An unreadable firmware leaves the board unknown
    hw_make(&hw, true, 0xC340, 0x00, 0x00);
    fw_dsi(&fw, 1);
    dm_console_identify(&hw, &fw, &c);
    dm_board_guess(&c, NULL, &hw, NULL, &b);
    CHECK_STR(b.board, "unknown");
    CHECK_EQ(b.sure, DM_SURE_UNKNOWN);
    CHECK(has_clue(&b, "No Wi-Fi module byte"));

    // The NAND chip's date
    hw_make(&hw, true, 0xC340, 0x00, 0x00);
    static const uint8_t cid[16] = { 0x15, 0x01, 0x00, 'M', 'A', 'G', '2', 'G', 'A', 0x11,
                                     0x12, 0x34, 0x56, 0x78, (10 << 4) | (2009 - 1997), 0 };
    hw.a7.cid_parsed_ok = 1;
    memcpy(hw.a7.cid_parsed, cid, 16);
    fw_dsi(&fw, 1);
    dm_console_identify(&hw, &fw, &c);
    dm_board_guess(&c, &fw, &hw, "TW1234567890", &b);
    CHECK(has_clue(&b, "NAND chip (Samsung) made Oct 2009: the board is from then"));
}

static void test_board_others(void)
{
    dm_hwinfo hw;
    dm_fw_info fw;
    dm_console c;
    dm_board_info b;

    // 3DS in DSi mode: the serial letter is only a guess
    hw_make(&hw, true, 0xC340, 0x00, 0x00);
    fw_dsi(&fw, 3);
    fw.wifi_version = 34;
    dm_console_identify(&hw, &fw, &c);
    CHECK(c.is_3ds);
    dm_board_guess(&c, &fw, &hw, "SW0123456789", &b);
    CHECK_STR(b.model, "Nintendo 3DS XL");
    CHECK_STR(b.model_no, "SPR-001");
    CHECK(b.model_guess && !b.model_sure);
    CHECK_STR(b.wifi, "DWM-W028 (AR6014)");
    CHECK_EQ(b.sure, DM_SURE_UNKNOWN);
    dm_console_refine(&c, &b);
    CHECK_STR(c.name, "Nintendo 3DS/2DS family");

    // Original DS, first power chip, firmware v5
    hw_make(&hw, false, 0x1440, 0x0C, 0x01);
    memset(&fw, 0, sizeof(fw));
    fw.valid = true;
    fw.console_type = 0xFF;
    fw.build_valid = true;
    static const uint8_t v5[5] = { 0x45, 0x14, 0x07, 0x12, 0x05 };
    memcpy(fw.build, v5, 5);
    dm_strlcpy(fw.version, "v5 (DS)", sizeof(fw.version));
    dm_console_identify(&hw, &fw, &c);
    dm_board_guess(&c, &fw, &hw, NULL, &b);
    CHECK_STR(b.model, "Nintendo DS");
    CHECK_STR(b.model_no, "NTR-001");
    CHECK_STR(b.board, "Early NTR-001 board");
    CHECK_EQ(b.sure, DM_SURE_LIKELY);
    CHECK(has_clue(&b, "Wi-Fi chip ID 1440: the original DS chip"));
    CHECK(has_clue(&b, "Firmware v5 (DS) from Dec 2005: made after that"));
    // FlashMe replaces the firmware: its date says nothing
    fw.flashme = true;
    dm_board_guess(&c, &fw, &hw, NULL, &b);
    CHECK(!has_clue(&b, "Firmware v5"));
    fw.flashme = false;

    // Late original DS with the DS Lite power chip
    hw_make(&hw, false, 0x1440, 0x41, 0x41);
    dm_console_identify(&hw, &fw, &c);
    CHECK_STR(c.name, "Nintendo DS (late model)");
    dm_board_guess(&c, &fw, &hw, NULL, &b);
    CHECK_STR(b.board, "Late NTR-001 board");
    CHECK(has_clue(&b, "Power chip has brightness levels"));

    // DS Lite: either board
    hw_make(&hw, false, 0xC340, 0x42, 0x42);
    fw.console_type = 0x20;
    dm_console_identify(&hw, &fw, &c);
    dm_board_guess(&c, &fw, &hw, NULL, &b);
    CHECK_STR(b.model_no, "USG-001");
    CHECK_STR(b.board, "C/USG-CPU-01 or -10");
    CHECK(has_clue(&b, "Wi-Fi chip ID C340"));

    // An emulator has no board
    hw_make(&hw, true, 0xC340, 0x00, 0x00);
    fw_dsi(&fw, 1);
    fw.generated_by_emulator = true;
    dm_console_identify(&hw, &fw, &c);
    dm_board_guess(&c, &fw, &hw, "TW1234567890", &b);
    CHECK_STR(b.board, "none: emulator");
    CHECK_EQ(b.sure, DM_SURE_YES);

    // What System Info shows
    hw_make(&hw, true, 0xC340, 0x00, 0x00);
    fw_dsi(&fw, 1);
    dm_console_identify(&hw, &fw, &c);
    dm_board_guess(&c, &fw, &hw, "TW1234567890", &b);
    dm_section s;
    sec_init(&s, "i_console", "Console", 0);
    dm_board_describe(&b, &s);
    sec_finish(&s);
    CHECK(tt_find(&s, "Motherboard") >= 0);
    CHECK(tt_find(&s, "C/TWL-CPU-01") >= 0);
    CHECK(tt_find(&s, "Likely") >= 0);
    CHECK(tt_find(&s, "Clue: Serial starts with T") >= 0);
    CHECK(tt_find(&s, "the board name is printed on the board") >= 0);
    CHECK(tt_find(&s, "1234567890") < 0); // the serial itself is never shown here
    sec_free(&s);
}

const tt_case board_tests[] = {
    TT_CASE(test_board_dsi),
    TT_CASE(test_board_others),
    { NULL, NULL },
};
