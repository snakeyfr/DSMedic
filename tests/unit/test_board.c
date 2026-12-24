// DS Medic - unit tests: model, motherboard and the date a console was made.
// SPDX-License-Identifier: MIT
#include "tt.h"

#include "board.h"

static dm_hwinfo hw;
static dm_fw_info fw;
static dm_console c;
static dm_board_info b;

static void ds_hardware(uint16_t wifi_id, uint8_t pm4)
{
    memset(&hw, 0, sizeof(hw));
    memset(&fw, 0, sizeof(fw));
    hw.arm7_ok = true;
    hw.a7.pm_ok = 1;
    hw.a7.wifi_id = wifi_id;
    hw.a7.pm[4] = hw.a7.pm[5] = pm4;
    fw.valid = true;
}

// chip: version of the main chip, 0 = not read. card: Wi-Fi card, 1 or 2.
// power: version of the power chip, 0 = not read.
static void dsi_hardware(bool dsi_mode, int chip, int card, uint8_t power)
{
    ds_hardware(0xC340, 0);
    hw.dsi_mode = hw.nand_ok = dsi_mode;
    hw.a7.chip_version = (uint8_t)chip;
    hw.a7.bptwl_ok = power != 0;
    hw.a7.bptwl[0] = power;
    fw.console_type = 0x57;
    fw.dsi_family_fw = true;
    fw.wifi_version = card == 1 ? 15 : 24;
    fw.wifi_board = (uint8_t)card;
}

static void nand_chip(int month, int year)
{
    static const uint8_t cid[15] = { 0x15, 0x01, 0x00, 'M', 'A', 'G', '2', 'G', 'A', 0x11, 0x12, 0x34, 0x56, 0x78 };
    memcpy(hw.a7.cid_parsed, cid, sizeof(cid));
    hw.a7.cid_parsed[14] = (uint8_t)(month << 4 | (year - 1997));
    hw.a7.cid_parsed_ok = 1;
}

static void guess(const char *serial, const char *made)
{
    dm_console_identify(&hw, &fw, &c);
    dm_board_guess(&c, &fw, &hw, serial, made, &b);
}

static void test_board_chip_version(void)
{
    CHECK_EQ(dm_dsi_chip_version(0x08A15123), 1);
    CHECK_EQ(dm_dsi_chip_version(0x08A23999), 1);
    CHECK_EQ(dm_dsi_chip_version(0x08201123), 2);
    CHECK_EQ(dm_dsi_chip_version(0x08204999), 2);
    CHECK_EQ(dm_dsi_chip_version(0x08C267B7), 0); // a 3DS
    CHECK_EQ(dm_dsi_chip_version(0x6B27D200), 0); // a New 3DS
    CHECK_EQ(dm_dsi_chip_version(0), 0);
}

// The small DSi: the main chip tells its two boards apart, whatever Wi-Fi card is in it.
static void test_board_small_dsi(void)
{
    for (int card = 1; card <= 2; card++)
    {
        dsi_hardware(true, 1, card, 0x33);
        nand_chip(2, 2009);
        guess("TW1234567890", "2009-03-21");
        CHECK_STR(b.model, "Nintendo DSi");
        CHECK_STR(b.short_name, "DSi");
        CHECK_STR(b.model_no, "TWL-001");
        CHECK(b.model_sure && !b.xl && !b.model_guess);
        CHECK_STR(b.board, "C/TWL-CPU-01");
        CHECK_STR(b.chip, "CPU TWL");
        CHECK_STR(b.wifi, card == 1 ? "DWM-W015" : "DWM-W024 or J27H020");
        CHECK_STR(b.made, "2009-03-21 (factory log)");
        CHECK_EQ(b.sure, DM_SURE_LIKELY);

        dsi_hardware(true, 2, card, 0x33);
        nand_chip(11, 2009);
        guess("TW1234567890", "");
        CHECK_STR(b.board, "C/TWL-CPU-10");
        CHECK_STR(b.chip, "CPU TWL A");
        CHECK_STR(b.made, "after 2009-11 (NAND chip)");
        CHECK_EQ(b.sure, DM_SURE_LIKELY);
    }
    // the console's name says it too
    CHECK_STR(c.name, "Nintendo DSi / DSi XL");
    dm_console_refine(&c, &b);
    CHECK_STR(c.name, "Nintendo DSi");
    CHECK_STR(c.short_name, "DSi");
    // a DSi made for testing
    guess("VW1234567890", NULL);
    CHECK_STR(b.model, "Nintendo DSi");
}

// Without the main chip's number only the NAND chip's date is left, and that
// says nothing about the summer of 2009.
static void test_board_nand_date(void)
{
    static const struct
    {
        int month, year;
        const char *board;
        dm_sureness sure;
    } k[] = {
        { 9, 2008, "C/TWL-CPU-01", DM_SURE_GUESS },
        { 5, 2009, "C/TWL-CPU-01", DM_SURE_GUESS },
        { 6, 2009, "C/TWL-CPU-01 or C/TWL-CPU-10", DM_SURE_UNKNOWN },
        { 9, 2009, "C/TWL-CPU-01 or C/TWL-CPU-10", DM_SURE_UNKNOWN },
        { 10, 2009, "C/TWL-CPU-10", DM_SURE_GUESS },
        { 9, 2012, "C/TWL-CPU-10", DM_SURE_GUESS },
        { 1, 2005, "C/TWL-CPU-01 or C/TWL-CPU-10", DM_SURE_UNKNOWN }, // before there was a DSi
        { 13, 2009, "C/TWL-CPU-01 or C/TWL-CPU-10", DM_SURE_UNKNOWN },
    };
    for (size_t i = 0; i < DM_ARRAY_LEN(k); i++)
    {
        dsi_hardware(true, 0, 1, 0x33);
        nand_chip(k[i].month, k[i].year);
        guess("TW1234567890", NULL);
        CHECK_STR(b.board, k[i].board);
        CHECK_EQ(b.sure, k[i].sure);
        CHECK_STR(b.chip, "");
    }
    CHECK_STR(b.made, "");
    // no NAND chip's date either
    dsi_hardware(true, 0, 1, 0x33);
    guess("TW1234567890", NULL);
    CHECK_STR(b.board, "C/TWL-CPU-01 or C/TWL-CPU-10");
    CHECK_EQ(b.sure, DM_SURE_UNKNOWN);
    CHECK_STR(b.made, "");
}

static void test_board_dsi_xl(void)
{
    dsi_hardware(true, 2, 2, 0xBB);
    guess("DW1234567890", NULL); // a test unit of the DSi XL
    CHECK_STR(b.model, "Nintendo DSi XL");
    guess("WW1234567890", "2010-04-08");
    CHECK_STR(b.model, "Nintendo DSi XL");
    CHECK_STR(b.short_name, "DSi XL");
    CHECK_STR(b.model_no, "UTL-001");
    CHECK_STR(b.board, "C/UTL-CPU-01");
    CHECK_STR(b.chip, "CPU TWL A");
    CHECK_STR(b.made, "2010-04-08 (factory log)");
    CHECK(b.xl && b.model_sure);
    dm_console_refine(&c, &b);
    CHECK_STR(c.name, "Nintendo DSi XL");
    CHECK_STR(c.short_name, "DSi XL");

    // no serial number: the power chip knows it too
    static const struct
    {
        uint8_t power;
        const char *model, *board;
    } k[] = {
        { 0xBB, "Nintendo DSi XL", "C/UTL-CPU-01" },
        { 0xB7, "Nintendo DSi XL", "C/UTL-CPU-01" },
        { 0x33, "Nintendo DSi", "C/TWL-CPU-10" },
        { 0x35, "Nintendo DSi / DSi XL", "not known" },
        { 0, "Nintendo DSi / DSi XL", "not known" },
    };
    for (size_t i = 0; i < DM_ARRAY_LEN(k); i++)
    {
        dsi_hardware(true, 2, 2, k[i].power);
        guess(NULL, NULL);
        CHECK_STR(b.model, k[i].model);
        CHECK_STR(b.board, k[i].board);
        CHECK_EQ(b.model_sure, k[i].power >= 0x33 && k[i].power != 0x35);
    }
    CHECK_EQ(b.sure, DM_SURE_UNKNOWN);
    dm_console_refine(&c, &b);
    CHECK_STR(c.name, "Nintendo DSi / DSi XL");
}

// In DS mode a DSi shows none of the chips that would tell.
static void test_board_dsi_in_ds_mode(void)
{
    dsi_hardware(false, 0, 1, 0);
    guess("", "");
    CHECK_EQ(c.model, DM_MODEL_DSI);
    CHECK_STR(b.model, "Nintendo DSi / DSi XL");
    CHECK_STR(b.board, "not known");
    CHECK_STR(b.wifi, "DWM-W015");
    CHECK_STR(b.made, "");
    CHECK_EQ(b.sure, DM_SURE_UNKNOWN);
    CHECK(!b.model_sure);
}

static void test_board_3ds(void)
{
    dsi_hardware(true, 0, 3, 0x33);
    fw.wifi_version = 34;
    guess("SW0123456789", "2012-08-01");
    CHECK(c.is_3ds);
    CHECK_STR(b.model, "Nintendo 3DS XL");
    CHECK_STR(b.model_no, "SPR-001");
    CHECK(b.model_guess && !b.model_sure);
    CHECK_STR(b.wifi, "DWM-W028");
    CHECK_STR(b.board, "not known");
    CHECK_STR(b.made, "");
    dm_console_refine(&c, &b);
    CHECK_STR(c.name, "Nintendo 3DS/2DS family");
}

static void test_board_ds(void)
{
    static const uint8_t v5[5] = { 0x45, 0x14, 0x07, 0x12, 0x05 }; // built 2005-12-07 14:45
    ds_hardware(0x1440, 0x0C);
    fw.console_type = 0xFF;
    fw.build_valid = true;
    memcpy(fw.build, v5, 5);
    guess(NULL, NULL);
    CHECK_STR(b.model, "Nintendo DS");
    CHECK_STR(b.model_no, "NTR-001");
    CHECK_STR(b.board, "older than C/NTR-CPU-20");
    CHECK_STR(b.made, "after 2005-12 (firmware)");
    CHECK_EQ(b.sure, DM_SURE_LIKELY);
    fw.flashme = true; // that is not the firmware it was made with
    guess(NULL, NULL);
    CHECK_STR(b.made, "");

    // a late one, with the DS Lite's power chip
    ds_hardware(0x1440, 0x41);
    fw.console_type = 0xFF;
    guess(NULL, NULL);
    CHECK_STR(c.name, "Nintendo DS (late model)");
    CHECK_STR(b.board, "C/NTR-CPU-20");

    ds_hardware(0xC340, 0x42);
    fw.console_type = 0x20;
    guess(NULL, NULL);
    CHECK_STR(b.model_no, "USG-001");
    CHECK_STR(b.board, "C/USG-CPU-01 or C/USG-CPU-10");

    ds_hardware(0x1440, 0x41); // the power chip did not answer
    hw.a7.pm_ok = 0;
    guess(NULL, NULL);
    CHECK_STR(b.board, "not known");
}

static void test_board_emulator(void)
{
    dsi_hardware(true, 1, 1, 0x33);
    fw.generated_by_emulator = true;
    guess("TW1234567890", "2009-03-21");
    CHECK_STR(b.board, "none: emulator");
    CHECK_STR(b.made, "");
}

// What System Info shows.
static void test_board_describe(void)
{
    dsi_hardware(true, 1, 1, 0x33);
    guess("TW1234567890", "2009-03-21");
    dm_section s;
    sec_init(&s, "i_console", "Console");
    dm_board_describe(&b, &s);
    sec_finish(&s);
    CHECK(tt_find(&s, "C/TWL-CPU-01") >= 0);
    CHECK(tt_find(&s, "Likely") >= 0);
    CHECK(tt_find(&s, "2009-03-21 (factory log)") >= 0);
    CHECK(tt_find(&s, "first version of the main chip") >= 0);
    CHECK(tt_find(&s, "Only the name printed on the board makes it certain.") >= 0);
    CHECK(tt_find(&s, "1234567890") < 0); // the serial number is not shown here
    sec_free(&s);
}

const tt_case board_tests[] = {
    TT_CASE(test_board_chip_version),
    TT_CASE(test_board_small_dsi),
    TT_CASE(test_board_nand_date),
    TT_CASE(test_board_dsi_xl),
    TT_CASE(test_board_dsi_in_ds_mode),
    TT_CASE(test_board_3ds),
    TT_CASE(test_board_ds),
    TT_CASE(test_board_emulator),
    TT_CASE(test_board_describe),
    { NULL, NULL },
};
