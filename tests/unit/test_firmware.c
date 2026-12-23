// DS Medic - firmware parser + console identification tests.
// SPDX-License-Identifier: MIT
#include <stdlib.h>

#include "console.h"
#include "firmware.h"
#include "hash.h"
#include "tt.h"

typedef struct
{
    uint8_t type;
    uint32_t size;
    const uint8_t *stamp;
    const char *ident;
    uint8_t wifi_version, wifi_board;
} fwspec;

static void put_user(uint8_t *u, uint16_t counter, const char *name, uint8_t lang)
{
    memset(u, 0, 0x100);
    dm_wr16le(u + 0x00, 5);
    u[0x02] = 3; // pink
    u[0x03] = 12;
    u[0x04] = 24;
    size_t nl = strlen(name);
    for (size_t i = 0; i < nl; i++)
        dm_wr16le(u + 0x06 + i * 2, (uint16_t)name[i]);
    dm_wr16le(u + 0x1A, (uint16_t)nl);
    const char *msg = "Hello";
    for (size_t i = 0; i < 5; i++)
        dm_wr16le(u + 0x1C + i * 2, (uint16_t)msg[i]);
    dm_wr16le(u + 0x50, 5);
    u[0x52] = 7;
    u[0x53] = 30;
    dm_wr16le(u + 0x58, 0x02DF);
    dm_wr16le(u + 0x5A, 0x032C);
    u[0x5C] = 0x20;
    u[0x5D] = 0x20;
    dm_wr16le(u + 0x5E, 0x0D3B);
    dm_wr16le(u + 0x60, 0x0CE7);
    u[0x62] = 0xE0;
    u[0x63] = 0xA0;
    dm_wr16le(u + 0x64, (uint16_t)(lang | (2 << 4) | 0xFC00)); // as a console writes it after the first-time setup
    u[0x66] = 26;
    dm_wr16le(u + 0x70, counter);
    dm_wr16le(u + 0x72, dm_crc16(0xFFFF, u, 0x70));
}

static uint8_t *make_fw(const fwspec *sp)
{
    uint8_t *fw = (uint8_t *)malloc(sp->size);
    memset(fw, 0xFF, sp->size);
    memset(fw, 0, 0x200);
    memcpy(fw + 0x08, sp->ident, 4);
    memcpy(fw + 0x18, sp->stamp, 5);
    fw[0x1D] = sp->type;
    uint32_t uoff = sp->size - 0x200;
    dm_wr16le(fw + 0x20, (uint16_t)(uoff / 8));
    dm_wr16le(fw + 0x2C, 0x138);
    fw[0x2F] = sp->wifi_version;
    static const uint8_t mac[6] = { 0x00, 0x09, 0xBF, 0x12, 0x34, 0x56 };
    memcpy(fw + 0x36, mac, 6);
    dm_wr16le(fw + 0x3C, 0x3FFE);
    fw[0x40] = 3;
    fw[0x41] = 0x94;
    fw[0x42] = 0x29;
    dm_wr16le(fw + 0x2A, dm_crc16(0, fw + 0x2C, 0x138));
    for (int i = 0x17C; i < 0x200; i++)
        fw[i] = 0xFF;
    if (sp->type == 0x57)
    {
        fw[0x1FD] = sp->wifi_board;
        fw[0x1FE] = 0x20;
    }
    put_user(fw + uoff, 10, "Medic", 1);
    put_user(fw + uoff + 0x100, 11, "Medic", 1);
    // AP slot 1
    uint8_t *ap = fw + uoff - 0x400;
    memset(ap, 0, 0x100);
    memcpy(ap + 0x40, "HomeNet", 7);
    ap[0xE7] = 0x00;
    ap[0xE8] = 7;
    ap[0xC0] = 192, ap[0xC1] = 168, ap[0xC2] = 1, ap[0xC3] = 50;
    dm_wr16le(ap + 0xEA, 1400);
    dm_wr16le(ap + 0xFE, dm_crc16(0, ap, 0xFE));
    return fw;
}

static const uint8_t stamp_v6[5] = { 0x33, 0x21, 0x05, 0x02, 0x06 };
static const uint8_t stamp_dsi[5] = { 0x00, 0x12, 0x01, 0x03, 0x08 };

static void test_fw_dslite(void)
{
    fwspec sp = { 0x20, 0x40000, stamp_v6, "MAC\0", 5, 0xFF };
    uint8_t *fw = make_fw(&sp);
    dm_fw_info fi;
    CHECK(dm_fw_parse(fw, sp.size, &fi));
    CHECK_EQ(fi.size, 0x40000);
    CHECK_EQ(fi.user_off, 0x3FE00);
    CHECK_STR(fi.version, "v6 (DS Lite)");
    CHECK(fi.wifi_crc_ok);
    CHECK(!fi.flashme);
    CHECK_EQ(fi.active, 1); // counter 11 newer than 10
    CHECK_STR(fi.us.name, "Medic");
    CHECK_STR(fi.us.message, "Hello");
    CHECK_EQ(fi.us.color, 3);
    CHECK_EQ(fi.us.language, 1);
    CHECK_EQ(fi.n_ap, 3);
    CHECK(fi.ap[0].configured && fi.ap[0].crc_ok);
    CHECK_STR(fi.ap[0].ssid, "HomeNet");
    CHECK(!fi.ap[1].configured);
    CHECK_STR(dm_color_name(fi.us.color), "Pink");

    dm_section s;
    sec_init(&s, "fw", "Firmware", 10);
    dm_fw_check(&fi, &s);
    sec_finish(&s);
    CHECK_EQ(s.score, 100);
    CHECK_EQ(tt_find(&s, "Both settings copies are intact"), ST_PASS);
    CHECK_EQ(tt_find(&s, "Calibration values look sane"), ST_PASS);
    sec_free(&s);

    // privacy masking in the descriptive listing
    sec_init(&s, "fwi", "Firmware info", 0);
    dm_fw_describe(&fi, &s, true);
    dm_fw_describe_wifi(&fi, &s, true);
    sec_finish(&s);
    CHECK(tt_find(&s, "Medic") < 0);
    CHECK(tt_find(&s, "HomeNet") < 0);
    CHECK(tt_find(&s, "00:09:BF:xx:xx:xx") >= 0);
    CHECK(tt_find(&s, "1-13") >= 0);
    CHECK(tt_find(&s, "192.168.1.50") < 0); // the fixed address of a saved connection
    CHECK(tt_find(&s, "IP (hidden) DNS auto MTU 1400") >= 0);
    sec_free(&s);
    sec_init(&s, "fwi", "Firmware info", 0);
    dm_fw_describe(&fi, &s, false);
    dm_fw_describe_wifi(&fi, &s, false);
    CHECK(tt_find(&s, "Medic") >= 0);
    CHECK(tt_find(&s, "HomeNet") >= 0);
    CHECK(tt_find(&s, "IP 192.168.1.50 DNS auto MTU 1400") >= 0);
    sec_free(&s);

    // Corrupt copy B -> active A, warning
    fw[0x3FE00 + 0x100 + 0x10] ^= 0x55;
    CHECK(dm_fw_parse(fw, sp.size, &fi));
    CHECK_EQ(fi.active, 0);
    sec_init(&s, "fw", "Firmware", 10);
    dm_fw_check(&fi, &s);
    sec_finish(&s);
    CHECK_EQ(tt_find(&s, "One settings copy is damaged"), ST_WARN);
    sec_free(&s);
    // Both corrupt -> FAIL
    fw[0x3FE00 + 0x10] ^= 0x55;
    CHECK(dm_fw_parse(fw, sp.size, &fi));
    CHECK_EQ(fi.active, -1);
    sec_init(&s, "fw", "Firmware", 10);
    dm_fw_check(&fi, &s);
    sec_finish(&s);
    CHECK_EQ(tt_find(&s, "Both user settings copies are corrupt"), ST_FAIL);
    CHECK(s.score < 70);
    sec_free(&s);
    // Wi-Fi CRC broken
    free(fw);
    fw = make_fw(&sp);
    fw[0x50] ^= 1;
    CHECK(dm_fw_parse(fw, sp.size, &fi));
    CHECK(!fi.wifi_crc_ok);
    sec_init(&s, "fw", "Firmware", 10);
    dm_fw_check(&fi, &s);
    sec_finish(&s);
    CHECK_EQ(tt_find(&s, "Wi-Fi config checksum mismatch"), ST_FAIL);
    sec_free(&s);
    // FlashMe area used
    free(fw);
    fw = make_fw(&sp);
    fw[0x180] = 0x12;
    CHECK(dm_fw_parse(fw, sp.size, &fi));
    CHECK(fi.flashme);
    free(fw);
}

static void test_fw_counter_wrap(void)
{
    fwspec sp = { 0x20, 0x40000, stamp_v6, "MAC\0", 5, 0xFF };
    uint8_t *fw = make_fw(&sp);
    // copy A counter 0x7F, copy B counter 0x00 -> B is newer (wraps)
    put_user(fw + 0x3FE00, 0x7F, "A", 1);
    put_user(fw + 0x3FF00, 0x00, "B", 1);
    dm_fw_info fi;
    CHECK(dm_fw_parse(fw, sp.size, &fi));
    CHECK_EQ(fi.active, 1);
    CHECK_STR(fi.us.name, "B");
    put_user(fw + 0x3FE00, 0x05, "A", 1);
    put_user(fw + 0x3FF00, 0x04, "B", 1);
    CHECK(dm_fw_parse(fw, sp.size, &fi));
    CHECK_EQ(fi.active, 0);
    // copy B only counts as newer when its counter is the very next one, as on a DS
    put_user(fw + 0x3FF00, 0x07, "B", 1);
    CHECK(dm_fw_parse(fw, sp.size, &fi));
    CHECK_EQ(fi.active, 0);
    put_user(fw + 0x3FF00, 0x05, "B", 1);
    CHECK(dm_fw_parse(fw, sp.size, &fi));
    CHECK_EQ(fi.active, 0);
    free(fw);
}

// The flash chips, by their JEDEC ID, and how much there is to read.
static void test_fw_chips(void)
{
    static const struct
    {
        uint32_t id;
        unsigned kb;
        const char *name;
        uint32_t read_ds, read_dsi; // with a blank header, but for the console type
    } k[] = {
        { 0x204012, 256, "ST M45PE20", 0x40000, 0x40000 },
        { 0x205012, 256, "ST M35PE20", 0x40000, 0x40000 },
        { 0x208013, 512, "ST M25PE40", 0x80000, 0x80000 },
        { 0x204011, 128, "ST M45PE10", 0x20000, 0x20000 },
        { 0x621100, 512, "Sanyo LE25FW403A", 0x80000, 0x80000 },
        { 0x6216FF, 256, "Sanyo LE25FW203T", 0x40000, 0x40000 },
        { 0x20580C, 4, "ST/Numonyx/Micron", 0x20000, 0x20000 }, // newer DSi consoles
        { 0x62620C, 4, "Sanyo/ON Semi", 0x20000, 0x20000 },     // New 3DS
        { 0xC22012, 256, "Macronix", 0x40000, 0x40000 },
        { 0x123400, 0, "Unknown vendor", 0x40000, 0x20000 },
        { 0x000000, 0, "No response", 0x40000, 0x20000 },
        { 0xFFFFFF, 0, "No response", 0x40000, 0x20000 },
    };
    uint8_t hdr[0x40];
    for (size_t i = 0; i < DM_ARRAY_LEN(k); i++)
    {
        unsigned kb = 99;
        CHECK_STR(dm_fw_chip(k[i].id, &kb), k[i].name);
        CHECK_EQ(kb, k[i].kb);
        memset(hdr, 0, sizeof(hdr));
        hdr[0x1D] = 0x20;
        CHECK_EQ(dm_fw_read_size(k[i].id, hdr), k[i].read_ds);
        hdr[0x1D] = 0x57;
        CHECK_EQ(dm_fw_read_size(k[i].id, hdr), k[i].read_dsi);
        // the settings are inside in any case
        dm_wr16le(hdr + 0x20, 0x7FE00 / 8);
        CHECK_EQ(dm_fw_read_size(k[i].id, hdr), 0x80000);
        dm_wr16le(hdr + 0x20, 0x1FE00 / 8);
        CHECK_EQ(dm_fw_read_size(k[i].id, hdr), k[i].read_dsi);
    }
}

// What the settings say about the first-time setup and the alarm.
static void test_fw_settings_bits(void)
{
    fwspec lite = { 0x20, 0x40000, stamp_v6, "MAC\0", 5, 0xFF }, dsi = { 0x57, 0x20000, stamp_dsi, "\0\0\0\0", 15, 1 };
    static const struct
    {
        uint16_t flags;
        bool user, language, lost;
    } k[] = {
        { 0xFC01, true, true, false },  // as a DSi's own menu writes it
        { 0xEC01, true, true, false },  // bit 12 has no meaning
        { 0xDC01, true, false, false }, // bit 13: the language
        { 0xF801, false, true, false }, { 0xF401, false, true, false }, // each of the four other bits
        { 0xBC01, false, true, false }, { 0x7C01, false, true, false },
        { 0xFE01, true, true, true },
        { 0x0000, false, false, false },
    };
    dm_fw_info fi;
    dm_section s;
    for (size_t i = 0; i < DM_ARRAY_LEN(k); i++)
    {
        for (int d = 0; d < 2; d++)
        {
            const fwspec *sp = d ? &dsi : &lite;
            uint8_t *fw = make_fw(sp), *u = fw + sp->size - 0x100; // copy B is newer
            dm_wr16le(u + 0x64, k[i].flags);
            dm_wr16le(u + 0x72, dm_crc16(0xFFFF, u, 0x70));
            CHECK(dm_fw_parse(fw, sp->size, &fi));
            CHECK_EQ(fi.active, 1);
            CHECK_EQ(fi.us.userinfo_ok, k[i].user);
            CHECK_EQ(fi.us.language_ok, k[i].language);
            CHECK_EQ(fi.us.settings_lost, k[i].lost);
            sec_init(&s, "fw", "Firmware", 10);
            dm_fw_check(&fi, &s);
            sec_finish(&s);
            // a DSi asks for nothing: it has its settings on the NAND
            CHECK_EQ(tt_find(&s, "'Settings lost' flag is set"), k[i].lost && !d ? ST_WARN : -1);
            CHECK_EQ(tt_find(&s, "First-time setup not finished"),
                     !(k[i].user && k[i].language) && !k[i].lost && !d ? ST_INFO : -1);
            sec_free(&s);
            free(fw);
        }
    }

    static const struct
    {
        uint8_t v;
        bool ds, dsi;
    } k_alarm[] = { { 0x00, false, false }, { 0x01, false, true }, { 0x7F, false, false }, { 0x80, true, true }, { 0xFF, true, true } };
    for (size_t i = 0; i < DM_ARRAY_LEN(k_alarm); i++)
    {
        for (int d = 0; d < 2; d++)
        {
            const fwspec *sp = d ? &dsi : &lite;
            uint8_t *fw = make_fw(sp), *u = fw + sp->size - 0x100;
            u[0x56] = k_alarm[i].v;
            dm_wr16le(u + 0x72, dm_crc16(0xFFFF, u, 0x70));
            CHECK(dm_fw_parse(fw, sp->size, &fi));
            bool on = d ? k_alarm[i].dsi : k_alarm[i].ds;
            CHECK_EQ(fi.us.alarm_on, on);
            sec_init(&s, "fwi", "Firmware info", 0);
            dm_fw_describe(&fi, &s, true);
            CHECK(tt_find(&s, on ? "07:30 (on)" : "07:30 (off)") >= 0);
            sec_free(&s);
            free(fw);
        }
    }
}

// How the saved connections are protected.
static void test_fw_connections(void)
{
    fwspec sp = { 0x57, 0x20000, stamp_dsi, "\0\0\0\0", 24, 2 };
    static const struct
    {
        uint8_t wep;
        const char *name;
    } k_wep[] = { { 0, "Open" },         { 1, "WEP 64-bit" },  { 2, "WEP 128-bit" }, { 3, "WEP 152-bit" },
                  { 5, "WEP 64-bit" },   { 6, "WEP 128-bit" }, { 7, "WEP 152-bit" }, { 4, "WEP ?" }, { 9, "WEP ?" } };
    static const struct
    {
        uint8_t wpa;
        const char *name;
    } k_wpa[] = { { 4, "WPA-PSK TKIP" }, { 5, "WPA2-PSK TKIP" }, { 6, "WPA-PSK AES" }, { 7, "WPA2-PSK AES" }, { 8, "WPA (other)" } };
    char want[64];
    dm_fw_info fi;
    dm_section s;
    for (size_t i = 0; i < DM_ARRAY_LEN(k_wep) + DM_ARRAY_LEN(k_wpa); i++)
    {
        bool wpa = i >= DM_ARRAY_LEN(k_wep);
        const char *name = wpa ? k_wpa[i - DM_ARRAY_LEN(k_wep)].name : k_wep[i].name;
        uint8_t *fw = make_fw(&sp), *ap1 = fw + 0x1FE00 - 0x400, *ap4 = fw + 0x1FE00 - 0xA00;
        memset(ap4, 0, 0x200);
        memcpy(ap4 + 0x40, "Advanced", 8);
        ap4[0xE8] = 8;
        if (wpa)
        {
            ap4[0xE7] = 0x10;
            ap4[0x181] = k_wpa[i - DM_ARRAY_LEN(k_wep)].wpa;
        }
        else
            ap1[0xE6] = ap4[0xE6] = k_wep[i].wep;
        dm_wr16le(ap1 + 0xFE, dm_crc16(0, ap1, 0xFE));
        dm_wr16le(ap4 + 0xFE, dm_crc16(0, ap4, 0xFE));
        dm_wr16le(ap4 + 0x1FE, dm_crc16(0, ap4 + 0x100, 0xFE));
        CHECK(dm_fw_parse(fw, sp.size, &fi));
        CHECK(fi.ap[3].configured && fi.ap[3].crc_ok && fi.ap[3].ext_crc_ok);
        sec_init(&s, "wifi", "Wi-Fi", 0);
        dm_fw_describe_wifi(&fi, &s, false);
        snprintf(want, sizeof(want), "\"Advanced\" %s", name);
        CHECK(tt_find(&s, want) >= 0);
        if (!wpa)
        {
            snprintf(want, sizeof(want), "\"HomeNet\" %s", name);
            CHECK(tt_find(&s, want) >= 0);
        }
        CHECK(tt_find(&s, "24 (DSi, DWM-W024)") >= 0);
        sec_free(&s);
        free(fw);
    }
}

// Damaged settings copies: a DS or DS Lite needs the user, a DSi writes them itself.
static void test_fw_damaged_copies(void)
{
    static const struct
    {
        fwspec sp;
        const char *one, *both; // the advice
        dm_status st_both;
        int score_one; // before a warning's limit of 95
    } k[] = {
        { { 0x20, 0x40000, stamp_v6, "MAC\0", 5, 0xFF }, "Saving any setting in the DS menu's System Settings", "at its next start", ST_FAIL, 90 },
        { { 0x57, 0x20000, stamp_dsi, "\0\0\0\0", 24, 2 }, "A DSi writes this copy anew", "one copy at each start", ST_WARN, 95 },
        { { 0x57, 0x20000, stamp_dsi, "\0\0\0\0", 34, 3 }, "they use the good copy", "Only DS games use these settings.", ST_WARN, 95 },
    };
    dm_fw_info fi;
    dm_section s;
    for (size_t i = 0; i < DM_ARRAY_LEN(k); i++)
    {
        uint8_t *fw = make_fw(&k[i].sp), *u = fw + k[i].sp.size - 0x200;
        u[0x110] ^= 0x55; // copy B
        CHECK(dm_fw_parse(fw, k[i].sp.size, &fi));
        CHECK_EQ(fi.dsi_family_fw && dm_fw_is_3ds(&fi), i == 2);
        sec_init(&s, "fw", "Firmware", 10);
        dm_fw_check(&fi, &s);
        sec_finish(&s);
        CHECK_EQ(tt_find(&s, "One settings copy is damaged"), ST_WARN);
        CHECK(tt_find(&s, k[i].one) >= 0);
        CHECK_EQ(s.score, k[i].score_one);
        CHECK_EQ(s.status, ST_WARN); // the console still has a good copy
        sec_free(&s);
        u[0x10] ^= 0x55; // and copy A
        CHECK(dm_fw_parse(fw, k[i].sp.size, &fi));
        sec_init(&s, "fw", "Firmware", 10);
        dm_fw_check(&fi, &s);
        sec_finish(&s);
        CHECK_EQ(tt_find(&s, "Both user settings copies are corrupt"), k[i].st_both);
        CHECK_EQ(s.status, k[i].st_both);
        CHECK(tt_find(&s, k[i].both) >= 0);
        CHECK(tt_find(&s, "A DSi writes") < 0 || i == 1); // not on a 3DS
        sec_free(&s);
        free(fw);
    }
}

// The language's quick look: as the whole firmware says, the extended settings included.
static void test_fw_quick_language(void)
{
    fwspec sp = { 0x20, 0x40000, stamp_v6, "MAC\0", 5, 0xFF };
    uint8_t *fw = make_fw(&sp), *u = fw + 0x3FF00; // copy B is newer
    for (int l = 0; l < 6; l++)
    {
        dm_wr16le(u + 0x64, (uint16_t)((dm_rd16le(u + 0x64) & ~7u) | (unsigned)l));
        dm_wr16le(u + 0x72, dm_crc16(0xFFFF, u, 0x70));
        CHECK_EQ(dm_fw_quick_language(fw + 0x3FE00), l);
    }
    u[0x74] = 1; // extended settings: Korean, which the flags do not have
    u[0x75] = 7;
    CHECK_EQ(dm_fw_quick_language(fw + 0x3FE00), 7);
    u[0x75] = 8;
    CHECK_EQ(dm_fw_quick_language(fw + 0x3FE00), -1);
    u[0x10] ^= 0x55; // copy B corrupt: copy A, English
    CHECK_EQ(dm_fw_quick_language(fw + 0x3FE00), 1);
    fw[0x3FE00 + 0x10] ^= 0x55;
    CHECK_EQ(dm_fw_quick_language(fw + 0x3FE00), -1);
    free(fw);
}

// The colour theme's quick look: header offset, then the copy in use.
static void test_fw_quick_color(void)
{
    fwspec sp = { 0x20, 0x40000, stamp_v6, "MAC\0", 5, 0xFF };
    uint8_t *fw = make_fw(&sp);
    CHECK_EQ(dm_fw_user_offset(fw), 0x3FE00);
    CHECK_EQ(dm_fw_quick_color(fw + 0x3FE00), 3); // both copies pink
    // copy B is newer and blue
    fw[0x3FF00 + 0x02] = 11;
    dm_wr16le(fw + 0x3FF72, dm_crc16(0xFFFF, fw + 0x3FF00, 0x70));
    CHECK_EQ(dm_fw_quick_color(fw + 0x3FE00), 11);
    // copy B corrupt: copy A wins
    fw[0x3FF00 + 0x10] ^= 0x55;
    CHECK_EQ(dm_fw_quick_color(fw + 0x3FE00), 3);
    // both corrupt: no colour
    fw[0x3FE00 + 0x10] ^= 0x55;
    CHECK_EQ(dm_fw_quick_color(fw + 0x3FE00), -1);
    // a valid copy with an impossible colour
    put_user(fw + 0x3FE00, 20, "A", 1);
    fw[0x3FE00 + 0x02] = 16;
    dm_wr16le(fw + 0x3FE72, dm_crc16(0xFFFF, fw + 0x3FE00, 0x70));
    CHECK_EQ(dm_fw_quick_color(fw + 0x3FE00), -1);
    // header offsets out of range
    dm_wr16le(fw + 0x20, 0x0100); // 0x800: inside the code area
    CHECK_EQ(dm_fw_user_offset(fw), 0);
    dm_wr16le(fw + 0x20, 0xFFFF); // past a 512 KB chip
    CHECK_EQ(dm_fw_user_offset(fw), 0);
    dm_wr16le(fw + 0x20, 0x3FC0); // DSi: 0x1FE00
    CHECK_EQ(dm_fw_user_offset(fw), 0x1FE00);
    free(fw);
}

static void test_fw_dsi_and_emulator(void)
{
    fwspec sp = { 0x57, 0x20000, stamp_dsi, "\0\0\0\0", 24, 2 };
    uint8_t *fw = make_fw(&sp);
    dm_fw_info fi;
    CHECK(dm_fw_parse(fw, sp.size, &fi));
    CHECK(fi.dsi_family_fw);
    CHECK_EQ(fi.n_ap, 6);
    CHECK_EQ(fi.wifi_board, 2);
    CHECK_STR(dm_wifi_board_name(fi.wifi_board), "DWM-W024 (DSi)");
    CHECK_STR(fi.version, "DSi/3DS (TWL)");
    CHECK(!fi.flashme);
    free(fw);

    fwspec mel = { 0x20, 0x40000, stamp_v6, "MELN", 5, 0xFF };
    fw = make_fw(&mel);
    memset(fw + 0x18, 0, 5);
    CHECK(dm_fw_parse(fw, mel.size, &fi));
    CHECK(fi.generated_by_emulator);
    CHECK_STR(fi.version, "Emulator-generated");
    free(fw);

    // The byte of the console type: the names of rare consoles too
    CHECK_STR(dm_fw_console_type_name(0x35), "Nintendo DS Lite (Korea)");
    CHECK_STR(dm_fw_console_type_name(0x00), "Nintendo DS (prototype)");
    CHECK_STR(dm_fw_console_type_name(0x01), "Nintendo DS Lite (kiosk)");
    CHECK_STR(dm_fw_console_type_name(0x99), "Unknown");

    // A chip that answers with nothing but FFh or 00h, and garbage that is too small
    uint8_t *blank = (uint8_t *)malloc(0x40000);
    memset(blank, 0xFF, 0x40000);
    CHECK(!dm_fw_parse(blank, 0x40000, &fi));
    memset(blank, 0, 0x40000);
    CHECK(!dm_fw_parse(blank, 0x40000, &fi));
    free(blank);
    uint8_t tiny[16] = { 0 };
    CHECK(!dm_fw_parse(tiny, sizeof(tiny), &fi));
    dm_section s;
    sec_init(&s, "fw", "Firmware", 10);
    dm_fw_check(&fi, &s);
    sec_finish(&s);
    CHECK_EQ(s.status, ST_FAIL);
    sec_free(&s);
}

static void test_calibration_quality(void)
{
    dm_user_settings u;
    memset(&u, 0, sizeof(u));
    char why[64];
    CHECK_EQ(dm_fw_calibration_quality(&u, why, sizeof(why)), 2);
    u.cal_adc_x1 = 0x02DF, u.cal_adc_y1 = 0x032C, u.cal_px1 = 0x20, u.cal_py1 = 0x20;
    u.cal_adc_x2 = 0x0D3B, u.cal_adc_y2 = 0x0CE7, u.cal_px2 = 0xE0, u.cal_py2 = 0xA0;
    CHECK_EQ(dm_fw_calibration_quality(&u, why, sizeof(why)), 0);
    u.cal_adc_x2 = 0x0200; // reversed
    CHECK_EQ(dm_fw_calibration_quality(&u, why, sizeof(why)), 2);
    u.cal_adc_x2 = 0x0D3B;
    u.cal_adc_y2 = 0x0500; // compressed scale
    CHECK_EQ(dm_fw_calibration_quality(&u, why, sizeof(why)), 1);
}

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

const tt_case firmware_tests[] = {
    TT_CASE(test_fw_dslite),        TT_CASE(test_fw_counter_wrap), TT_CASE(test_fw_quick_color), TT_CASE(test_fw_quick_language),
    TT_CASE(test_fw_dsi_and_emulator), TT_CASE(test_fw_chips), TT_CASE(test_fw_settings_bits), TT_CASE(test_fw_connections),
    TT_CASE(test_fw_damaged_copies),
    TT_CASE(test_calibration_quality), TT_CASE(test_console_identify), TT_CASE(test_cid_decode),
    TT_CASE(test_sd_cid_decode),     { NULL, NULL },
};
