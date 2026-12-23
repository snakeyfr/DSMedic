// DS Medic - unit tests: what the NAND chip and the SD card say about themselves (CID).
// SPDX-License-Identifier: MIT
#include "console.h"
#include "tt.h"

static void test_cid_decode(void)
{
    // Big-endian MMC CID: MID 15 (Samsung), OID 01, PNM "BAG4FA", PRV 0x10,
    // PSN 0x12345678, MDT month 3 year 13 (2010)
    uint8_t be[16] = { 0x15, 0x00, 0x01, 'B', 'A', 'G', '4', 'F', 'A', 0x10, 0x12, 0x34, 0x56, 0x78, 0x3D, 0x00 };
    dm_mmc_cid c;
    CHECK(dm_cid_decode(be, &c));
    CHECK_EQ(c.mid, 0x15);
    CHECK_STR(c.pnm, "BAG4FA");
    CHECK_EQ(c.month, 3);
    CHECK_EQ(c.year, 2010);
    CHECK_EQ(c.psn, 0x12345678);
    CHECK_STR(dm_mmc_vendor(c.mid), "Samsung");
    // the DSi controller order is the reverse of bytes 0..14
    uint8_t raw[16], back[16];
    for (int i = 0; i < 15; i++)
        raw[i] = be[14 - i];
    raw[15] = 0;
    dm_cid_from_raw(raw, back);
    CHECK(memcmp(back, be, 15) == 0);
    dm_hwinfo hw;
    memset(&hw, 0, sizeof(hw));
    hw.a7.cid_ok = 1;
    memcpy(hw.a7.cid, raw, 16);
    dm_section s;
    sec_init(&s, "e", "eMMC", 0);
    dm_emmc_describe(&hw, &s, true);
    CHECK(tt_find(&s, "Samsung") >= 0);
    CHECK(tt_find(&s, "BAG4FA rev 1.0") >= 0);
    CHECK(tt_find(&s, "(hidden)") >= 0);
    CHECK(tt_find(&s, "12345678") < 0);
    sec_free(&s);
}

static void test_sd_cid_decode(void)
{
    // SD CID: MID 03 (SanDisk), OID "SD", PNM "SC32G", PRV 8.0, PSN
    // 0x12345678, MDT 2019-06 (offset 19, month 6 -> 0x136)
    uint8_t be[16] = { 0x03, 'S', 'D', 'S', 'C', '3', '2', 'G', 0x80, 0x12, 0x34, 0x56, 0x78, 0x01, 0x36, 0x00 };
    dm_sd_cid c;
    CHECK(dm_sd_cid_decode(be, &c));
    CHECK_EQ(c.mid, 0x03);
    CHECK_STR(c.oid, "SD");
    CHECK_STR(c.pnm, "SC32G");
    CHECK_EQ(c.prv, 0x80);
    CHECK_EQ(c.psn, 0x12345678);
    CHECK_EQ(c.year, 2019);
    CHECK_EQ(c.month, 6);
    CHECK_STR(dm_sd_vendor(0x03), "SanDisk");
    dm_hwinfo hw;
    memset(&hw, 0, sizeof(hw));
    hw.a7.sd_cid_ok = 1;
    memcpy(hw.a7.sd_cid, be, 16);
    dm_section s;
    sec_init(&s, "sd", "SD", 0);
    dm_sdcard_describe(&hw, &s, true);
    CHECK(tt_find(&s, "SanDisk (MID 03, OEM \"SD\")") >= 0);
    CHECK(tt_find(&s, "SC32G rev 8.0") >= 0);
    CHECK(tt_find(&s, "06/2019") >= 0);
    CHECK(tt_find(&s, "12345678") < 0); // serial hidden in privacy mode
    sec_free(&s);
    sec_init(&s, "sd", "SD", 0);
    dm_sdcard_describe(&hw, &s, false);
    CHECK(tt_find(&s, "SD serial: 12345678") >= 0);
    // privacy mode switched while the result is there: the serial goes, nothing else, and comes back
    int lines = s.nlines;
    dm_sdcard_privacy(&hw, &s, true);
    CHECK(tt_find(&s, "SD serial: (hidden)") >= 0);
    CHECK(tt_find(&s, "12345678") < 0);
    CHECK(tt_find(&s, "SC32G rev 8.0") >= 0);
    dm_sdcard_privacy(&hw, &s, true); // twice changes nothing
    CHECK(tt_find(&s, "SD serial: (hidden)") >= 0);
    dm_sdcard_privacy(&hw, &s, false);
    CHECK(tt_find(&s, "SD serial: 12345678") >= 0);
    CHECK_EQ(s.nlines, lines);
    sec_free(&s);
    // a result without the card's lines stays as it is
    sec_init(&s, "sd", "SD", 0);
    sec_skip(&s, "Cancelled");
    dm_sdcard_privacy(&hw, &s, false);
    CHECK_EQ(s.nlines, 1);
    CHECK(tt_find(&s, "12345678") < 0);
    sec_free(&s);
    // unbranded card: no manufacturer ID
    be[0] = 0x00;
    memcpy(hw.a7.sd_cid, be, 16);
    sec_init(&s, "sd", "SD", 0);
    dm_sdcard_describe(&hw, &s, true);
    CHECK(tt_find(&s, "counterfeit") >= 0);
    sec_free(&s);
    // invalid month
    be[14] = 0x30;
    CHECK(!dm_sd_cid_decode(be, &c));
}

const tt_case chip_ids_tests[] = {
    TT_CASE(test_cid_decode), TT_CASE(test_sd_cid_decode), { NULL, NULL },
};
