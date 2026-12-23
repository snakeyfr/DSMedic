// DS Medic - reads the firmware chip's contents.
//
// The firmware chip of a DS holds its menu, the Wi-Fi calibration, the saved
// internet connections and the user's settings (name, language, touch screen
// calibration, twice). On a DSi and 3DS the menu is on the NAND, and the chip
// has only the rest, for DS games.
//
// Sources: GBATEK ("DS Firmware Serial Flash Memory" to "DS Firmware User
// Settings") for the layout and the chips, and DS-Homebrew's dsbf_dump for the
// console types and for chips that do not state their size.
// SPDX-License-Identifier: MIT
#include "firmware.h"
#include "hash.h"

#include <string.h>

// Official NDS firmware builds, identified by the build timestamp stored at
// header offset 0x18 (BCD minute, hour, day, month, year).
static const struct
{
    uint8_t stamp[5];
    const char *name;
} known_fw[] = {
    { { 0x07, 0x11, 0x05, 0x10, 0x04 }, "v1 (DS)" },
    { { 0x51, 0x09, 0x26, 0x11, 0x04 }, "v2 (DS)" },
    { { 0x51, 0x08, 0x28, 0x02, 0x05 }, "v3 (DS)" },
    { { 0x48, 0x14, 0x06, 0x06, 0x05 }, "v4 (DS)" },
    { { 0x45, 0x14, 0x07, 0x12, 0x05 }, "v5 (DS)" },
    { { 0x33, 0x21, 0x05, 0x02, 0x06 }, "v6 (DS Lite)" },
    { { 0x19, 0x11, 0x08, 0x03, 0x06 }, "v7 (DS Lite)" },
    { { 0x15, 0x21, 0x09, 0x06, 0x05 }, "iQue v1" },
    { { 0x35, 0x15, 0x26, 0x04, 0x06 }, "iQue v2 (Lite)" },
    { { 0x30, 0x21, 0x09, 0x11, 0x06 }, "Korean v1 (Lite)" },
};

uint32_t dm_fw_read_size(uint32_t jedec, const uint8_t hdr[0x40])
{
    // The 4 KB chips of newer DSi and 3DS consoles answer like a 128 KB chip:
    // the part between their two ends reads as FFh.
    unsigned kb;
    dm_fw_chip(jedec, &kb);
    uint32_t size = kb >= 128 && kb <= 1024 ? kb * 1024 : 0x20000;
    if (!kb && hdr[0x1D] != 0x57)
        size = 0x40000;
    // the settings are the last thing on the chip, so it is at least that big
    uint32_t uoff = dm_fw_user_offset(hdr);
    while (uoff && size < uoff + 0x200)
        size *= 2;
    return size;
}

static void parse_us(const uint8_t *d, dm_user_settings *u, bool dsi)
{
    memset(u, 0, sizeof(*u));
    u->version = dm_rd16le(d + 0x00);
    u->color = d[0x02];
    u->birth_month = d[0x03];
    u->birth_day = d[0x04];
    unsigned nlen = DM_MIN(dm_rd16le(d + 0x1A), 10);
    dm_utf16_to_ascii(u->name, sizeof(u->name), d + 0x06, nlen);
    unsigned mlen = DM_MIN(dm_rd16le(d + 0x50), 26);
    dm_utf16_to_ascii(u->message, sizeof(u->message), d + 0x1C, mlen);
    u->alarm_hour = d[0x52];
    u->alarm_min = d[0x53];
    // on a DS, bit 7 (with other bits below it); a DSi writes 0 or 1
    u->alarm_on = (d[0x56] & 0x80) || (dsi && d[0x56] == 1);
    u->cal_adc_x1 = dm_rd16le(d + 0x58);
    u->cal_adc_y1 = dm_rd16le(d + 0x5A);
    u->cal_px1 = d[0x5C];
    u->cal_py1 = d[0x5D];
    u->cal_adc_x2 = dm_rd16le(d + 0x5E);
    u->cal_adc_y2 = dm_rd16le(d + 0x60);
    u->cal_px2 = d[0x62];
    u->cal_py2 = d[0x63];
    u->flags = dm_rd16le(d + 0x64);
    u->base_language = u->flags & 7;
    u->language = u->base_language;
    u->gba_bottom = (u->flags >> 3) & 1;
    u->brightness = (u->flags >> 4) & 3;
    u->autoboot = (u->flags >> 6) & 1;
    u->settings_lost = (u->flags >> 9) & 1;
    // bits 10, 11, 14 and 15 mean the same; bit 12 has no meaning
    u->userinfo_ok = (u->flags & 0xCC00) == 0xCC00;
    u->language_ok = (u->flags >> 13) & 1;
    u->year = d[0x66];
    u->rtc_adjust = d[0x67];
    u->rtc_offset = (int32_t)dm_rd32le(d + 0x68);
    if (d[0x74] == 1)
    {
        u->language = d[0x75];
        u->lang_mask = dm_rd16le(d + 0x76);
    }
}

static void parse_ap(const uint8_t *p, dm_ap_slot *ap, bool extended)
{
    memset(ap, 0, sizeof(*ap));
    ap->extended = extended;
    ap->status = p[0xE7];
    ap->configured = ap->status != 0xFF && !dm_all_bytes(p, 0x100, 0xFF) && !dm_all_bytes(p, 0x100, 0x00);
    ap->crc_ok = dm_crc16(0, p, 0xFE) == dm_rd16le(p + 0xFE);
    if (extended)
        ap->ext_crc_ok = dm_crc16(0, p + 0x100, 0xFE) == dm_rd16le(p + 0x1FE);
    unsigned slen = p[0xE8];
    if (slen == 0 || slen > 32)
        slen = 32;
    memcpy(ap->ssid, p + 0x40, slen);
    ap->ssid[slen] = '\0';
    for (unsigned i = 0; i < slen; i++)
    {
        if (ap->ssid[i] == '\0')
            break;
        if ((uint8_t)ap->ssid[i] < 0x20 || (uint8_t)ap->ssid[i] > 0x7E)
            ap->ssid[i] = '?';
    }
    memcpy(ap->ip, p + 0xC0, 4);
    memcpy(ap->gateway, p + 0xC4, 4);
    memcpy(ap->dns1, p + 0xC8, 4);
    memcpy(ap->dns2, p + 0xCC, 4);
    ap->subnet_bits = p[0xD0];
    ap->wep_mode = p[0xE6];
    ap->mtu = dm_rd16le(p + 0xEA);
    if (extended)
        ap->security = p[0x181];
}

// Checks the two 256-byte user settings copies at d and picks the one in
// use: the valid copy, or with both valid the second one if its counter is the
// next after the first one's, and else the first one, as a DS does it.
// Returns 0, 1 or -1 when neither is valid.
static int us_pick(const uint8_t *d, dm_us_copy copy[2])
{
    for (int k = 0; k < 2; k++)
    {
        const uint8_t *u = d + k * 0x100;
        dm_us_copy *c = &copy[k];
        c->present = !dm_all_bytes(u, 0x100, 0xFF) && !dm_all_bytes(u, 0x100, 0x00);
        c->counter = dm_rd16le(u + 0x70);
        c->crc_stored = dm_rd16le(u + 0x72);
        c->crc_calc = dm_crc16(0xFFFF, u, 0x70);
        c->crc_ok = c->present && c->crc_calc == c->crc_stored;
        c->ext_present = u[0x74] == 1;
        c->ext_crc_ok = !c->ext_present || dm_crc16(0xFFFF, u + 0x74, 0x8A) == dm_rd16le(u + 0xFE);
    }
    if (copy[0].crc_ok && copy[1].crc_ok)
        return copy[1].counter == ((copy[0].counter + 1) & 0x7F) ? 1 : 0;
    if (copy[0].crc_ok)
        return 0;
    if (copy[1].crc_ok)
        return 1;
    return -1;
}

uint32_t dm_fw_user_offset(const uint8_t hdr[0x40])
{
    uint32_t uoff = (uint32_t)dm_rd16le(hdr + 0x20) * 8;
    return (uoff >= 0x1000 && uoff <= 0x80000 - 0x200) ? uoff : 0;
}

int dm_fw_quick_color(const uint8_t us[0x200])
{
    dm_us_copy copy[2];
    int a = us_pick(us, copy);
    if (a < 0)
        return -1;
    uint8_t c = us[a * 0x100 + 0x02];
    return c < 16 ? c : -1;
}

int dm_fw_quick_language(const uint8_t us[0x200])
{
    dm_us_copy copy[2];
    int a = us_pick(us, copy);
    if (a < 0)
        return -1;
    dm_user_settings u;
    parse_us(us + a * 0x100, &u, false);
    return u.language < 8 ? u.language : -1;
}

bool dm_fw_parse(const uint8_t *fw, uint32_t size, dm_fw_info *o)
{
    memset(o, 0, sizeof(*o));
    o->active = -1;
    if (fw == NULL || size < 0x200 || dm_all_bytes(fw, 0x200, 0xFF) || dm_all_bytes(fw, 0x200, 0x00))
        return false;

    o->console_type = fw[0x1D];
    memcpy(o->build, fw + 0x18, 5);
    o->build_valid = true;
    for (int i = 0; i < 5; i++)
        if (!dm_bcd_valid(o->build[i]))
            o->build_valid = false;
    if (o->build_valid)
    {
        unsigned mi = dm_bcd2bin(o->build[0]), h = dm_bcd2bin(o->build[1]), d = dm_bcd2bin(o->build[2]),
                 mo = dm_bcd2bin(o->build[3]);
        if (mi > 59 || h > 23 || d < 1 || d > 31 || mo < 1 || mo > 12)
            o->build_valid = false;
    }
    for (int i = 0; i < 4; i++)
    {
        uint8_t c = fw[0x08 + i];
        o->ident[i] = (c >= 0x20 && c < 0x7F) ? (char)c : '.';
    }
    o->ident[4] = '\0';
    o->generated_by_emulator = memcmp(fw + 0x08, "MELN", 4) == 0;
    o->gui_crc = dm_rd16le(fw + 0x04);
    o->boot_crc = dm_rd16le(fw + 0x06);
    o->data_crc = dm_rd16le(fw + 0x26);

    // Wi-Fi calibration block
    o->wifi_crc_stored = dm_rd16le(fw + 0x2A);
    o->wifi_len = dm_rd16le(fw + 0x2C);
    if (o->wifi_len > 0 && 0x2C + (uint32_t)o->wifi_len <= 0x200)
    {
        o->wifi_crc_calc = dm_crc16(0, fw + 0x2C, o->wifi_len);
        o->wifi_crc_ok = o->wifi_crc_calc == o->wifi_crc_stored;
    }
    o->wifi_version = fw[0x2F];
    memcpy(o->mac, fw + 0x36, 6);
    o->channels = dm_rd16le(fw + 0x3C);
    o->rf_type = fw[0x40];
    o->rf_bits = fw[0x41];
    o->rf_entries = fw[0x42];
    o->wifi_board = fw[0x1FD];
    o->wifi_flash = fw[0x1FE];
    o->dsi_family_fw = (o->console_type == 0x57);

    // Firmware version
    o->version[0] = '\0';
    for (size_t i = 0; i < DM_ARRAY_LEN(known_fw); i++)
    {
        if (memcmp(known_fw[i].stamp, o->build, 5) == 0)
        {
            dm_strlcpy(o->version, known_fw[i].name, sizeof(o->version));
            break;
        }
    }
    if (o->version[0] == '\0')
    {
        if (o->generated_by_emulator)
            dm_strlcpy(o->version, "Emulator-generated", sizeof(o->version));
        else if (o->dsi_family_fw)
            dm_strlcpy(o->version, "DSi/3DS (TWL)", sizeof(o->version));
        else
            dm_strlcpy(o->version, "Unknown build", sizeof(o->version));
    }

    // FlashMe keeps its data in the otherwise unused 0x17C..0x1FF area of
    // DS-family firmware. DSi firmware uses 0x1FD/0x1FE for Wi-Fi info.
    if (!o->dsi_family_fw && !o->generated_by_emulator)
        o->flashme = !dm_all_bytes(fw + 0x17C, 0x200 - 0x17C, 0xFF);

    // User settings location
    uint32_t uoff = (uint32_t)dm_rd16le(fw + 0x20) * 8;
    if (uoff < 0x1000 || uoff + 0x200 > size)
    {
        // Fall back to "last 512 bytes of the chip"
        if (size >= 0x20000)
            uoff = size - 0x200;
        else
            uoff = 0;
    }
    o->user_off = uoff;
    o->size = uoff ? uoff + 0x200 : size;
    o->valid = (uoff != 0);

    if (uoff)
    {
        o->active = us_pick(fw + uoff, o->copy);
        parse_us(fw + uoff + (o->active >= 0 ? o->active : 0) * 0x100, &o->us, o->dsi_family_fw);

        // Access point slots: 3 classic slots, plus 3 DSi extended slots.
        if (uoff >= 0x400)
        {
            for (int n = 0; n < 3; n++)
                parse_ap(fw + uoff - 0x400 + n * 0x100, &o->ap[n], false);
            o->n_ap = 3;
        }
        if (o->dsi_family_fw && uoff >= 0xA00)
        {
            for (int n = 0; n < 3; n++)
                parse_ap(fw + uoff - 0xA00 + n * 0x200, &o->ap[3 + n], true);
            o->n_ap = 6;
        }
    }
    return o->valid;
}

bool dm_fw_is_3ds(const dm_fw_info *fi)
{
    if (!fi->valid || fi->generated_by_emulator)
        return false;
    // the version only counts when its block is not damaged
    return (fi->dsi_family_fw && fi->wifi_board == 3) || (fi->wifi_crc_ok && fi->wifi_version != 15 && fi->wifi_version != 24);
}
