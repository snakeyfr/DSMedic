// DS Medic - firmware parser + console identification tests.
// SPDX-License-Identifier: MIT
#include <stdlib.h>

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
    sec_init(&s, "fw", "Firmware");
    dm_fw_check(&fi, &s);
    sec_finish(&s);
    CHECK_EQ(s.n_warn + s.n_fail, 0);
    CHECK_EQ(tt_find(&s, "Both settings copies are intact"), ST_PASS);
    CHECK_EQ(tt_find(&s, "The stored touch calibration can work"), ST_PASS);
    sec_free(&s);

    // privacy masking in the descriptive listing
    sec_init(&s, "fwi", "Firmware info");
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
    sec_init(&s, "fwi", "Firmware info");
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
    sec_init(&s, "fw", "Firmware");
    dm_fw_check(&fi, &s);
    sec_finish(&s);
    CHECK_EQ(tt_find(&s, "One settings copy is damaged"), ST_WARN);
    sec_free(&s);
    // Both corrupt -> FAIL
    fw[0x3FE00 + 0x10] ^= 0x55;
    CHECK(dm_fw_parse(fw, sp.size, &fi));
    CHECK_EQ(fi.active, -1);
    sec_init(&s, "fw", "Firmware");
    dm_fw_check(&fi, &s);
    sec_finish(&s);
    CHECK_EQ(tt_find(&s, "Both user settings copies are corrupt"), ST_FAIL);
    sec_free(&s);
    // Wi-Fi CRC broken
    free(fw);
    fw = make_fw(&sp);
    fw[0x50] ^= 1;
    CHECK(dm_fw_parse(fw, sp.size, &fi));
    CHECK(!fi.wifi_crc_ok);
    sec_init(&s, "fw", "Firmware");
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
            sec_init(&s, "fw", "Firmware");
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
            sec_init(&s, "fwi", "Firmware info");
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
        sec_init(&s, "wifi", "Wi-Fi");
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
    } k[] = {
        { { 0x20, 0x40000, stamp_v6, "MAC\0", 5, 0xFF }, "Saving any setting in the DS menu's System Settings", "at its next start", ST_FAIL },
        { { 0x57, 0x20000, stamp_dsi, "\0\0\0\0", 24, 2 }, "A DSi writes this copy anew", "one copy at each start", ST_WARN },
        { { 0x57, 0x20000, stamp_dsi, "\0\0\0\0", 34, 3 }, "they use the good copy", "Only DS games use these settings.", ST_WARN },
    };
    dm_fw_info fi;
    dm_section s;
    for (size_t i = 0; i < DM_ARRAY_LEN(k); i++)
    {
        uint8_t *fw = make_fw(&k[i].sp), *u = fw + k[i].sp.size - 0x200;
        u[0x110] ^= 0x55; // copy B
        CHECK(dm_fw_parse(fw, k[i].sp.size, &fi));
        CHECK_EQ(fi.dsi_family_fw && dm_fw_is_3ds(&fi), i == 2);
        sec_init(&s, "fw", "Firmware");
        dm_fw_check(&fi, &s);
        sec_finish(&s);
        CHECK_EQ(tt_find(&s, "One settings copy is damaged"), ST_WARN);
        CHECK(tt_find(&s, k[i].one) >= 0);
        CHECK_EQ(s.n_warn, 1);
        CHECK_EQ(s.status, ST_WARN); // the console still has a good copy
        sec_free(&s);
        u[0x10] ^= 0x55; // and copy A
        CHECK(dm_fw_parse(fw, k[i].sp.size, &fi));
        sec_init(&s, "fw", "Firmware");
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
    sec_init(&s, "fw", "Firmware");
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
    u.cal_adc_x2 = 0x1000; // the controller's readings end at 0xFFF
    CHECK_EQ(dm_fw_calibration_quality(&u, why, sizeof(why)), 2);
    u.cal_adc_x2 = 0x0FF0, u.cal_px2 = 0x90; // nothing beyond pixel 0x90 could be touched
    CHECK_EQ(dm_fw_calibration_quality(&u, why, sizeof(why)), 1);
    CHECK_STR(why, "it leaves part of the screen out of reach");
}

const tt_case firmware_tests[] = {
    TT_CASE(test_fw_dslite), TT_CASE(test_fw_counter_wrap), TT_CASE(test_fw_quick_color),
    TT_CASE(test_fw_quick_language), TT_CASE(test_fw_dsi_and_emulator), TT_CASE(test_fw_chips),
    TT_CASE(test_fw_settings_bits), TT_CASE(test_fw_connections), TT_CASE(test_fw_damaged_copies),
    TT_CASE(test_calibration_quality), { NULL, NULL },
};
