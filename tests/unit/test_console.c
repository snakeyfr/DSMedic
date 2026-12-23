// DS Medic - unit tests: which console it is, from what its chips and its firmware say.
// SPDX-License-Identifier: MIT
#include "console.h"
#include "firmware.h"
#include "tt.h"

static void hw_base(dm_hwinfo *hw, bool dsi, uint16_t wid, uint8_t pm4, uint8_t pm5)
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

static void test_console_identify(void)
{
    dm_hwinfo hw;
    dm_console c;
    dm_fw_info fw;
    memset(&fw, 0, sizeof(fw));
    fw.valid = true;

    hw_base(&hw, false, 0x1440, 0x0C, 0x01);
    fw.console_type = 0xFF;
    dm_console_identify(&hw, &fw, &c);
    CHECK_EQ(c.model, DM_MODEL_DS);
    CHECK(!c.cpu20);
    CHECK_EQ(c.backlight_levels, 2);
    CHECK(!c.has_nand && !c.has_sd && !c.has_cameras);

    hw_base(&hw, false, 0x1440, 0x41, 0x41);
    dm_console_identify(&hw, &fw, &c);
    CHECK_EQ(c.model, DM_MODEL_DS);
    CHECK(c.cpu20);
    CHECK_EQ(c.backlight_levels, 4);

    hw_base(&hw, false, 0xC340, 0x42, 0x42);
    fw.console_type = 0x20;
    dm_console_identify(&hw, &fw, &c);
    CHECK_EQ(c.model, DM_MODEL_DS_LITE);
    CHECK_STR(c.short_name, "DS Lite");
    fw.console_type = 0x63;
    dm_console_identify(&hw, &fw, &c);
    CHECK_EQ(c.model, DM_MODEL_IQUE_LITE);

    // DSi in DSi mode
    hw_base(&hw, true, 0xC340, 0x00, 0x00);
    fw.console_type = 0x57;
    fw.wifi_version = 24;
    fw.wifi_board = 2;
    fw.dsi_family_fw = true;
    dm_console_identify(&hw, &fw, &c);
    CHECK_EQ(c.model, DM_MODEL_DSI);
    CHECK(c.has_nand && c.has_sd && c.has_cameras && c.has_wpa);
    CHECK_EQ(c.cpu_mhz, 134);
    CHECK_EQ(c.ram_mb, 16);
    CHECK(c.retail);

    // DSi running in DS mode (flashcart on DSi): its Wi-Fi board says that it is no 3DS
    hw_base(&hw, false, 0xC340, 0x00, 0x00);
    dm_console_identify(&hw, &fw, &c);
    CHECK_EQ(c.model, DM_MODEL_DSI);
    CHECK_STR(c.short_name, "DSi");
    CHECK(c.dsi_family);
    CHECK(!c.has_nand);
    // ... and with a board that DS Medic does not know, it can be either
    fw.wifi_board = 9;
    dm_console_identify(&hw, &fw, &c);
    CHECK_EQ(c.model, DM_MODEL_DSI_FAMILY);
    CHECK_STR(c.name, "DSi/3DS family (DS mode)");
    fw.wifi_board = 2;

    // 3DS: another version of the Wi-Fi settings than a DSi's, or its Wi-Fi board's number
    hw_base(&hw, true, 0xC340, 0x00, 0x00);
    fw.wifi_version = 34;
    fw.wifi_crc_ok = true;
    dm_console_identify(&hw, &fw, &c);
    CHECK_EQ(c.model, DM_MODEL_3DS);
    CHECK(c.is_3ds);
    // with a damaged block that version means nothing: this stays a DSi
    fw.wifi_crc_ok = false;
    dm_console_identify(&hw, &fw, &c);
    CHECK_EQ(c.model, DM_MODEL_DSI);
    fw.wifi_board = 3;
    dm_console_identify(&hw, &fw, &c);
    CHECK_EQ(c.model, DM_MODEL_3DS);
    fw.wifi_board = 2;
    fw.wifi_crc_ok = true;
    // 3DS by NCSD
    fw.wifi_version = 24;
    hw.nand_ncsd = true;
    dm_console_identify(&hw, &fw, &c);
    CHECK_EQ(c.model, DM_MODEL_3DS);
    CHECK(!c.has_nand);

    // The DSi firmware byte marks the DSi family even if PM reg 5 is set
    hw_base(&hw, false, 0xC340, 0x42, 0x42);
    fw.console_type = 0x57;
    dm_console_identify(&hw, &fw, &c);
    CHECK_EQ(c.model, DM_MODEL_DSI);
    CHECK(c.dsi_family);

    // melonDS in DS mode: its firmware says DS Lite and the emulator does
    // not mirror PM register 4 at register 5
    hw_base(&hw, false, 0xC340, 0x40, 0x00);
    fw.console_type = 0x20;
    fw.dsi_family_fw = false;
    fw.generated_by_emulator = true;
    dm_console_identify(&hw, &fw, &c);
    CHECK_EQ(c.model, DM_MODEL_DS_LITE);
    CHECK(!c.dsi_family);
    CHECK_STR(c.emulator, "melonDS");
    // ... and when it emulates a DSi (app in DS mode), its firmware says DSi
    hw_base(&hw, false, 0xC340, 0x40, 0x00);
    fw.console_type = 0x57;
    fw.dsi_family_fw = true;
    dm_console_identify(&hw, &fw, &c);
    CHECK_EQ(c.model, DM_MODEL_DSI);
    CHECK(c.dsi_family);
    fw.generated_by_emulator = false;

    // ARM7 silent: fall back to firmware byte
    hw_base(&hw, false, 0, 0, 0);
    hw.arm7_ok = false;
    fw.console_type = 0x20;
    dm_console_identify(&hw, &fw, &c);
    CHECK_EQ(c.model, DM_MODEL_DS_LITE);
    fw.console_type = 0x01;
    dm_console_identify(&hw, &fw, &c);
    CHECK_EQ(c.model, DM_MODEL_DS_LITE);
    fw.console_type = 0x00;
    dm_console_identify(&hw, &fw, &c);
    CHECK_EQ(c.model, DM_MODEL_DS);

    // Emulators
    fw.generated_by_emulator = true;
    dm_console_identify(&hw, &fw, &c);
    CHECK_STR(c.emulator, "melonDS");
    fw.generated_by_emulator = false;
    strcpy(hw.emulator_id, "no$gba v3.05");
    dm_console_identify(&hw, &fw, &c);
    CHECK_STR(c.emulator, "no$gba");
    static const struct
    {
        char raw[17];
        const char *id, *name;
    } k_ids[] = {
        { "melonDS 1.0\0\0\0\0\0", "melonDS 1.0", "melonDS" }, // with a real console's firmware, too
        { "no$gba v2.7     ", "no$gba v2.7     ", "no$gba" },
        { "", "", "" },                                             // a console
        { "\xFF\xFF\xFF\xFF\xFF\xFF\xFF\xFF\xFF\xFF\xFF\xFF\xFF\xFF\xFF\xFF", "", "" },
        { "abc", "", "" },
        { "abcd\0\0x", "", "" },
        { "1234567", "", "" },
    };
    for (size_t i = 0; i < DM_ARRAY_LEN(k_ids); i++)
    {
        dm_emulator_id((const uint8_t *)k_ids[i].raw, hw.emulator_id);
        CHECK_STR(hw.emulator_id, k_ids[i].id);
        dm_console_identify(&hw, &fw, &c);
        CHECK_STR(c.emulator, k_ids[i].name);
    }

    // describe functions don't crash and mask the console ID
    hw_base(&hw, true, 0xC340, 0, 0);
    hw.a7.consoleid_ok = 1;
    hw.a7.bptwl_ok = 1;
    hw.a7.rtc_ok = 1;
    uint8_t dt[7] = { 0x26, 0x12, 0x20, 0x00, 0x14, 0x30, 0x00 };
    memcpy(hw.a7.rtc_dt, dt, 7);
    hw.a7.fw_ok = 1;
    hw.a7.jedec = 0x204012;
    dm_section s;
    sec_init(&s, "sys", "System", 0);
    dm_console_identify(&hw, &fw, &c);
    dm_console_describe(&hw, &c, &s, true);
    dm_scfg_describe(&hw, &s);
    dm_pm_describe(&hw, &c, &s);
    dm_bptwl_describe(&hw, &s);
    dm_rtc_describe(&hw, &s);
    dm_emmc_describe(&hw, &s, true);
    sec_finish(&s);
    CHECK(tt_find(&s, "present (hidden for privacy)") >= 0);
    CHECK(tt_find(&s, "2026-12-20 Sun 14:30:00") >= 0);
    sec_free(&s);

    // the power chip of a DSi: only the backlight switches are in use there
    static const uint8_t k_pm_dsi[6] = { 0x0D, 0x00, 0xFF, 0xFF, 0x41, 0x00 }, k_pm_lite[6] = { 0x0D, 0x01, 0x01, 0x03, 0x4A, 0x4A };
    dm_console pc = { .dsi_family = true, .backlight_levels = 5 };
    hw.a7.pm_ok = 1;
    memcpy(hw.a7.pm, k_pm_dsi, 6);
    sec_init(&s, "pm", "Power", 0);
    dm_pm_describe(&hw, &pc, &s);
    CHECK(tt_find(&s, "0D: top BL on, bottom BL on") >= 0);
    CHECK(tt_find(&s, "00 FF FF 41 00 (not used on a DSi)") >= 0);
    CHECK(tt_find(&s, "ext power") < 0 && tt_find(&s, "gain") < 0 && tt_find(&s, "amp") < 0);
    sec_free(&s);
    pc = (dm_console){ .backlight_levels = 4 };
    memcpy(hw.a7.pm, k_pm_lite, 6);
    sec_init(&s, "pm", "Power", 0);
    dm_pm_describe(&hw, &pc, &s);
    CHECK(tt_find(&s, "0D: amp on, top BL on, bottom BL on") >= 0);
    CHECK(tt_find(&s, "01: battery LOW") >= 0);
    CHECK(tt_find(&s, "03: mic gain 160x") >= 0);
    CHECK(tt_find(&s, "4A: backlight 2/3, ext power yes") >= 0);
    sec_free(&s);
    // the clock page in 12-hour mode: 2 hours + the PM flag is 14:00
    hw.a7.rtc_stat1 = 0;
    hw.a7.rtc_dt[4] = 0x40 | 0x02;
    sec_init(&s, "clk", "Clock", 0);
    dm_rtc_describe(&hw, &s);
    CHECK(tt_find(&s, "2026-12-20 Sun 14:30:00") >= 0);
    CHECK(tt_find(&s, "12h, POC") >= 0);
    sec_free(&s);
    hw.a7.rtc_dt[4] = 0x02; // the same without it: 02:00
    sec_init(&s, "clk", "Clock", 0);
    dm_rtc_describe(&hw, &s);
    CHECK(tt_find(&s, "2026-12-20 Sun 02:30:00") >= 0);
    sec_free(&s);
    hw.a7.rtc_stat1 = 2; // 24-hour mode: the chip sets the flag from noon on, and the hour stands as it is
    hw.a7.rtc_dt[4] = 0x40 | 0x14;
    sec_init(&s, "sys", "System", 0);
    dm_rtc_describe(&hw, &s);
    CHECK(tt_find(&s, "2026-12-20 Sun 14:30:00") >= 0);
    dm_console_describe(&hw, &c, &s, true);
    dm_scfg_describe(&hw, &s);
    CHECK(tt_find(&s, "204012 (ST M45PE20, 256 KB)") >= 0);
    CHECK(tt_find(&s, "ARM9 134 MHz") >= 0);
    sec_free(&s);
}

const tt_case console_tests[] = {
    TT_CASE(test_console_identify), { NULL, NULL },
};
