// DS Medic - firmware flash parser and checks.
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
#include "lang.h"

#include <stdio.h>

#include "hash.h"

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

const char *dm_fw_console_type_name(uint8_t t)
{
    switch (t)
    {
        case 0xFF:
            return "Nintendo DS";
        case 0x20:
            return "Nintendo DS Lite";
        case 0x57:
            return "Nintendo DSi/3DS";
        case 0x43:
            return "iQue DS";
        case 0x63:
            return "iQue DS Lite";
        case 0x35:
            return "Nintendo DS Lite (Korea)";
        case 0x00:
            return "Nintendo DS (prototype)";
        case 0x01:
            return "Nintendo DS Lite (kiosk)";
        default:
            return "Unknown";
    }
}

const char *dm_color_name(uint8_t c)
{
    static const char *names[16] = { "Gray",       "Brown",     "Red",       "Pink",        "Orange",
                                      "Yellow",     "Lime",      "Green",     "Dark green",  "Sea green",
                                      "Light blue", "Blue",      "Dark blue", "Dark purple", "Purple",
                                      "Magenta" };
    return c < 16 ? names[c] : "Unknown";
}

const char *dm_language_name(uint8_t l)
{
    static const char *names[8] = { "Japanese", "English", "French",  "German",
                                    "Italian",  "Spanish", "Chinese", "Korean" };
    return l < 8 ? names[l] : "Unknown";
}

const char *dm_wifi_board_name(uint8_t b)
{
    switch (b)
    {
        case 1:
            return "DWM-W015 (DSi)";
        case 2:
            return "DWM-W024 (DSi)";
        case 3:
            return "DWM-W028 (3DS)";
        default:
            return "Unknown";
    }
}

// The Wi-Fi configuration's version, which goes with the Wi-Fi module.
const char *dm_wifi_cfg_name(uint8_t version)
{
    switch (version)
    {
        case 0:
            return "DS, firmware v1 to v4";
        case 3:
            return "DS, firmware v5";
        case 5:
            return "DS Lite, firmware v6 and v7";
        case 6:
            return "DS Lite, DWM-W006";
        case 15:
            return "DSi, DWM-W015";
        case 24:
            return "DSi, DWM-W024";
        case 34:
            return "New 3DS";
        default:
            return "Unknown";
    }
}

const char *dm_jedec_vendor(uint8_t id)
{
    switch (id)
    {
        case 0x20:
            return "ST/Numonyx/Micron";
        case 0xC2:
            return "Macronix";
        case 0x62:
            return "Sanyo/ON Semi";
        case 0x1F:
            return "Atmel/Adesto";
        case 0xEF:
            return "Winbond";
        case 0xBF:
            return "SST/Microchip";
        case 0x9D:
            return "ISSI/PMC";
        case 0x01:
            return "Spansion/Cypress";
        case 0x37:
            return "AMIC";
        case 0x8C:
            return "ESMT";
        case 0xC8:
            return "GigaDevice";
        case 0x00:
        case 0xFF:
            return "No response";
        default:
            return "Unknown vendor";
    }
}

const char *dm_fw_chip(uint32_t jedec, unsigned *kb)
{
    static const struct
    {
        uint32_t id, mask;
        uint16_t kb;
        const char *name;
    } k_chips[] = {
        { 0x204012, 0xFFFFFF, 256, "ST M45PE20" },
        { 0x205012, 0xFFFFFF, 256, "ST M35PE20" },
        { 0x208013, 0xFFFFFF, 512, "ST M25PE40" },
        { 0x204011, 0xFFFFFF, 128, "ST M45PE10" },
        // the third byte of these two is not their size
        { 0x621100, 0xFFFF00, 512, "Sanyo LE25FW403A" },
        { 0x621600, 0xFFFF00, 256, "Sanyo LE25FW203T" },
    };
    for (size_t i = 0; i < DM_ARRAY_LEN(k_chips); i++)
    {
        if ((jedec & k_chips[i].mask) == k_chips[i].id)
        {
            *kb = k_chips[i].kb;
            return k_chips[i].name;
        }
    }
    // the third byte of most chips is their size as a power of two
    unsigned cap = jedec & 0xFF;
    *kb = cap >= 10 && cap <= 24 ? 1u << (cap - 10) : 0;
    return dm_jedec_vendor((uint8_t)(jedec >> 16));
}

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

static int abs_i(int v)
{
    return v < 0 ? -v : v;
}

static bool all_bytes(const uint8_t *p, size_t n, uint8_t v)
{
    for (size_t i = 0; i < n; i++)
        if (p[i] != v)
            return false;
    return true;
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
    ap->configured = ap->status != 0xFF && !all_bytes(p, 0x100, 0xFF) && !all_bytes(p, 0x100, 0x00);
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
        c->present = !all_bytes(u, 0x100, 0xFF) && !all_bytes(u, 0x100, 0x00);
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
    if (fw == NULL || size < 0x200 || all_bytes(fw, 0x200, 0xFF) || all_bytes(fw, 0x200, 0x00))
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
        o->flashme = !all_bytes(fw + 0x17C, 0x200 - 0x17C, 0xFF);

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

int dm_fw_calibration_quality(const dm_user_settings *u, char *why, size_t whylen)
{
    if (why && whylen)
        why[0] = '\0';
    if ((u->cal_adc_x1 == 0 && u->cal_adc_x2 == 0) || (u->cal_adc_x1 == 0xFFFF && u->cal_adc_x2 == 0xFFFF))
    {
        if (why)
            phrase(why, whylen, "calibration data missing");
        return 2;
    }
    if (u->cal_adc_x1 > 4095 || u->cal_adc_x2 > 4095 || u->cal_adc_y1 > 4095 || u->cal_adc_y2 > 4095)
    {
        if (why)
            phrase(why, whylen, "ADC value out of 12-bit range");
        return 2;
    }
    int dpx = (int)u->cal_px2 - (int)u->cal_px1;
    int dpy = (int)u->cal_py2 - (int)u->cal_py1;
    int dax = (int)u->cal_adc_x2 - (int)u->cal_adc_x1;
    int day = (int)u->cal_adc_y2 - (int)u->cal_adc_y1;
    if (dpx <= 0 || dpy <= 0 || dax <= 0 || day <= 0 || u->cal_py2 > 191)
    {
        if (why)
            phrase(why, whylen, "calibration points reversed/invalid");
        return 2;
    }
    // ADC counts per pixel; healthy screens sit roughly at 10-18 (X), 14-26 (Y)
    int sx100 = dax * 100 / dpx;
    int sy100 = day * 100 / dpy;
    int q = 0;
    if (sx100 < 700 || sx100 > 2400 || sy100 < 900 || sy100 > 3200)
    {
        if (why)
            phrase(why, whylen, "unusual scale (%d.%02d x / %d.%02d y ADC/px)", sx100 / 100, sx100 % 100,
                   sy100 / 100, sy100 % 100);
        q = 1;
    }
    if (dpx < 64 || dpy < 48)
    {
        if (why)
            phrase(why, whylen, "calibration points too close together");
        q = DM_MAX(q, 1);
    }
    // Extrapolated raw value at the screen edges should stay inside 0..4095
    int x0 = u->cal_adc_x1 - u->cal_px1 * sx100 / 100;
    int x255 = u->cal_adc_x1 + (255 - u->cal_px1) * sx100 / 100;
    int y0 = u->cal_adc_y1 - u->cal_py1 * sy100 / 100;
    int y191 = u->cal_adc_y1 + (191 - u->cal_py1) * sy100 / 100;
    if (x0 < -600 || x255 > 4700 || y0 < -600 || y191 > 4700)
    {
        if (why)
            phrase(why, whylen, "calibration offset is far off-center");
        q = DM_MAX(q, 1);
    }
    return q;
}

static void fmt_ip(char *out, size_t n, const uint8_t ip[4], bool hide)
{
    if (ip[0] == 0 && ip[1] == 0 && ip[2] == 0 && ip[3] == 0)
        snprintf(out, n, "auto");
    else if (hide)
        phrase(out, n, "(hidden)");
    else
        snprintf(out, n, "%u.%u.%u.%u", ip[0], ip[1], ip[2], ip[3]);
}

static const char *wep_name(uint8_t m)
{
    switch (m > 4 ? m - 4 : m) // 5 to 7: the key was typed as text
    {
        case 0:
            return "Open";
        case 1:
            return "WEP 64-bit";
        case 2:
            return "WEP 128-bit";
        case 3:
            return "WEP 152-bit";
        default:
            return "WEP ?";
    }
}

// How a saved connection is protected.
static const char *security_name(const dm_ap_slot *a)
{
    if (!a->extended || a->security == 0)
        return wep_name(a->wep_mode);
    switch (a->security)
    {
        case 4:
            return "WPA-PSK TKIP";
        case 5:
            return "WPA2-PSK TKIP";
        case 6:
            return "WPA-PSK AES";
        case 7:
            return "WPA2-PSK AES";
        default:
            return "WPA (other)";
    }
}

void dm_fw_check(const dm_fw_info *fi, dm_section *s)
{
    if (!fi->valid)
    {
        sec_fail(s, 60, "Firmware header unreadable or blank");
        sec_note(s, "The firmware chip did not return sane data.");
        return;
    }
    sec_kv(s, ST_INFO, "Console type", "%s (0x%02X)", dm_fw_console_type_name(fi->console_type),
           fi->console_type);
    sec_kv(s, ST_INFO, "Firmware", "%s", fi->version);

    // User settings copies. A DSi has its settings on the NAND. At each start
    // of its own menu it writes them into this chip too, for DS games, over the
    // older copy. A 3DS keeps only the color and the message for DS games here.
    const bool dsi = fi->dsi_family_fw, is_3ds = dsi && dm_fw_is_3ds(fi);
    sec_head(s, "User settings (2 copies)");
    for (int k = 0; k < 2; k++)
    {
        const dm_us_copy *c = &fi->copy[k];
        // with one good copy, or on a DSi, nothing is lost yet
        const dm_status bad = fi->active >= 0 || dsi ? ST_WARN : ST_FAIL;
        sec_kv(s, c->crc_ok ? ST_PASS : bad, k == 0 ? "Copy A" : "Copy B", "%s, count %u, CRC %04X%s",
               c->present ? (c->crc_ok ? "valid" : "CORRUPT") : "blank", c->counter & 0x7F, c->crc_stored,
               c->crc_ok ? "" : " (bad)");
    }
    if (fi->copy[0].crc_ok && fi->copy[1].crc_ok)
        sec_pass(s, "Both settings copies are intact");
    else if (fi->active >= 0)
    {
        sec_warn(s, dsi ? 4 : 10, "One settings copy is damaged");
        if (is_3ds)
            sec_note(s, "Only DS games use these settings, and they use the good copy.");
        else if (dsi)
            sec_note(s, "Only DS games use these settings. A DSi writes this copy anew when its own menu starts.");
        else
            sec_note(s, "The console uses the good copy. Saving any setting in the DS menu's System Settings rewrites the "
                        "bad one.");
    }
    else if (dsi)
    {
        sec_warn(s, 15, "Both user settings copies are corrupt");
        if (is_3ds)
            sec_note(s, "Only DS games use these settings.");
        else
            sec_note(s, "Only DS games use these settings. A DSi writes them anew when its own menu starts: one copy at "
                        "each start.");
    }
    else
    {
        sec_fail(s, 40, "Both user settings copies are corrupt");
        sec_note(s, "The DS asks for its language, your name, the date and the touch calibration at its next start.");
    }
    if (fi->active >= 0)
    {
        const dm_us_copy *c = &fi->copy[fi->active];
        if (c->ext_present && !c->ext_crc_ok)
            sec_warn(s, 5, "Extended (language) settings checksum bad");
        if (fi->us.settings_lost && !dsi)
            sec_warn(s, 5, "'Settings lost' flag is set (prompt at boot)");
        else if (!dsi && (!fi->us.userinfo_ok || !fi->us.language_ok))
            sec_info(s, "First-time setup not finished: the DS asks for it when it starts");
    }

    // Wi-Fi calibration data
    sec_head(s, "Wi-Fi calibration block");
    if (fi->wifi_crc_ok)
        sec_pass(s, "Wi-Fi config checksum OK (%u bytes)", fi->wifi_len);
    else if (fi->dsi_family_fw)
        sec_warn(s, 15, "Wi-Fi config checksum mismatch (%04X vs %04X)", fi->wifi_crc_stored, fi->wifi_crc_calc);
    else
    {
        sec_fail(s, 25, "Wi-Fi config checksum mismatch (%04X vs %04X)", fi->wifi_crc_stored, fi->wifi_crc_calc);
        sec_note(s, "Wireless may fail. Firmware may be damaged.");
    }
    if (all_bytes(fi->mac, 6, 0x00) || all_bytes(fi->mac, 6, 0xFF))
        sec_fail(s, 15, "MAC address is blank");
    else if (fi->mac[0] & 1)
        sec_warn(s, 5, "MAC address is a multicast address (odd)");
    else
        sec_pass(s, "MAC address present");
    if ((fi->channels & 0x7FFE) == 0)
        sec_warn(s, 10, "No Wi-Fi channels enabled in firmware");

    int bad_ap = 0, used_ap = 0;
    for (int i = 0; i < fi->n_ap; i++)
    {
        if (!fi->ap[i].configured)
            continue;
        used_ap++;
        if (!fi->ap[i].crc_ok || (fi->ap[i].extended && !fi->ap[i].ext_crc_ok))
        {
            bad_ap++;
            sec_warn(s, 5, "Connection slot %d checksum mismatch", i + 1);
        }
    }
    if (used_ap)
        sec_kv(s, bad_ap ? ST_WARN : ST_PASS, "WFC slots", "%d configured, %d damaged", used_ap, bad_ap);
    else
        sec_kv(s, ST_INFO, "WFC slots", "none configured");

    // Touch calibration
    sec_head(s, "Touch calibration data");
    char why[64];
    int q = dm_fw_calibration_quality(&fi->us, why, sizeof(why));
    if (q == 0)
        sec_pass(s, "Calibration values look sane");
    else if (q == 1)
    {
        sec_warn(s, 8, "Calibration looks unusual: %s", why);
        sec_note(s, "Recalibrate: System Settings > Touch Screen.");
    }
    else
    {
        sec_fail(s, 20, "Calibration broken: %s", why);
        sec_note(s, "Recalibrate: System Settings > Touch Screen.");
    }

    if (fi->flashme)
        sec_info(s, "FlashMe custom firmware detected");
    if (fi->generated_by_emulator)
        sec_info(s, "Firmware ID 'MELN': emulator-generated image");
}

void dm_fw_describe(const dm_fw_info *fi, dm_section *s, bool privacy)
{
    char tmp[64];
    sec_head(s, "Firmware chip");
    dm_fmt_size(tmp, sizeof(tmp), fi->size);
    sec_kv(s, ST_NONE, "Size", "%s (0x%X)", tmp, (unsigned)fi->size);
    sec_kv(s, ST_NONE, "Console byte", "0x%02X = %s", fi->console_type, dm_fw_console_type_name(fi->console_type));
    sec_kv(s, ST_NONE, "Version", "%s", fi->version);
    if (fi->build_valid)
        sec_kv(s, ST_NONE, "Build date", "20%02u-%02u-%02u %02u:%02u", dm_bcd2bin(fi->build[4]),
               dm_bcd2bin(fi->build[3]), dm_bcd2bin(fi->build[2]), dm_bcd2bin(fi->build[1]),
               dm_bcd2bin(fi->build[0]));
    else
        sec_kv(s, ST_NONE, "Build date", "n/a (%02X %02X %02X %02X %02X)", fi->build[0], fi->build[1],
               fi->build[2], fi->build[3], fi->build[4]);
    sec_kv(s, ST_NONE, "Identifier", "'%s'", fi->ident);
    sec_kv(s, ST_NONE, "Code CRCs", "boot %04X gui %04X data %04X", fi->boot_crc, fi->gui_crc, fi->data_crc);
    sec_kv(s, ST_NONE, "Settings at", "0x%05X / 0x%05X", (unsigned)fi->user_off, (unsigned)fi->user_off + 0x100);
    sec_kv(s, ST_NONE, "FlashMe", "%s", fi->flashme ? "installed" : "not detected");

    const dm_user_settings *u = &fi->us;
    sec_head(s, "User profile");
    if (privacy)
    {
        sec_kv(s, ST_NONE, "Nickname", "(hidden, %d chars)", (int)strlen(u->name));
        sec_kv(s, ST_NONE, "Message", "(hidden)");
        sec_kv(s, ST_NONE, "Birthday", "(hidden)");
    }
    else
    {
        sec_kv(s, ST_NONE, "Nickname", "%s", u->name[0] ? u->name : "(none)");
        sec_kv(s, ST_NONE, "Message", "%s", u->message[0] ? u->message : "(none)");
        sec_kv(s, ST_NONE, "Birthday", "%02u/%02u (MM/DD)", u->birth_month, u->birth_day);
    }
    sec_kv(s, ST_NONE, "Color", "%u (%s)", u->color, dm_color_name(u->color));
    sec_kv(s, ST_NONE, "Language", "%s%s", dm_language_name(u->language),
           u->language != u->base_language ? " (extended)" : "");
    if (u->lang_mask)
        sec_kv(s, ST_NONE, "Lang. mask", "0x%04X", u->lang_mask);
    sec_kv(s, ST_NONE, "Alarm", "%02u:%02u (%s)", u->alarm_hour, u->alarm_min, u->alarm_on ? "on" : "off");
    sec_kv(s, ST_NONE, "Boot mode", "%s", u->autoboot ? "auto-start cartridge" : "show menu");
    sec_kv(s, ST_NONE, "GBA screen", "%s", u->gba_bottom ? "bottom" : "top");
    sec_kv(s, ST_NONE, "Brightness", "level %u (DS Lite power-on)", u->brightness);
    sec_kv(s, ST_NONE, "Date set in", "20%02u", u->year);
    sec_kv(s, ST_NONE, "RTC offset", "%ld s", (long)u->rtc_offset);
    sec_kv(s, ST_NONE, "Settings bits", "0x%04X (lost:%d user:%d language:%d)", u->flags, u->settings_lost,
           u->userinfo_ok, u->language_ok);
    sec_kv(s, ST_NONE, "Profile ver.", "%u", u->version);
    for (int k = 0; k < 2; k++)
        sec_kv(s, ST_NONE, k == 0 ? "Copy A" : "Copy B", "cnt %3u crc %04X/%04X %s%s", fi->copy[k].counter & 0x7F,
               fi->copy[k].crc_stored, fi->copy[k].crc_calc, fi->copy[k].crc_ok ? "ok" : "BAD",
               fi->active == k ? " <active" : "");

    sec_head(s, "Touch calibration points");
    sec_kv(s, ST_NONE, "Point 1", "ADC %4u,%4u -> px %3u,%3u", u->cal_adc_x1, u->cal_adc_y1, u->cal_px1, u->cal_py1);
    sec_kv(s, ST_NONE, "Point 2", "ADC %4u,%4u -> px %3u,%3u", u->cal_adc_x2, u->cal_adc_y2, u->cal_px2, u->cal_py2);
    int dpx = (int)u->cal_px2 - u->cal_px1, dpy = (int)u->cal_py2 - u->cal_py1;
    if (dpx > 0 && dpy > 0)
    {
        int sx = ((int)u->cal_adc_x2 - u->cal_adc_x1) * 100 / dpx;
        int sy = ((int)u->cal_adc_y2 - u->cal_adc_y1) * 100 / dpy;
        sec_kv(s, ST_NONE, "Scale", "%d.%02d x, %d.%02d y ADC/px", sx / 100, abs_i(sx % 100), sy / 100,
               abs_i(sy % 100));
    }
}

void dm_fw_describe_wifi(const dm_fw_info *fi, dm_section *s, bool privacy)
{
    char tmp[48];
    dm_fmt_mac(tmp, sizeof(tmp), fi->mac, privacy);
    sec_kv(s, ST_NONE, "MAC address", "%s", tmp);
    sec_kv(s, ST_NONE, "Cfg version", "%u (%s)", fi->wifi_version, dm_wifi_cfg_name(fi->wifi_version));
    sec_kv(s, ST_NONE, "RF chip type", "%u (%u bits x %u entries)", fi->rf_type, fi->rf_bits, fi->rf_entries);
    // channel list, e.g. "1-13" or "1,6,11"
    char ch[64];
    size_t pos = 0;
    ch[0] = '\0';
    for (int c = 1; c <= 14; c++)
    {
        if (!((fi->channels >> c) & 1))
            continue;
        int e = c;
        while (e + 1 <= 14 && ((fi->channels >> (e + 1)) & 1))
            e++;
        int w;
        if (e > c)
            w = snprintf(ch + pos, sizeof(ch) - pos, "%s%d-%d", pos ? "," : "", c, e);
        else
            w = snprintf(ch + pos, sizeof(ch) - pos, "%s%d", pos ? "," : "", c);
        if (w < 0 || (size_t)w >= sizeof(ch) - pos)
            break;
        pos += (size_t)w;
        c = e;
    }
    sec_kv(s, ST_NONE, "Channels", "%s (mask %04X)", ch[0] ? ch : "none", fi->channels);
    sec_kv(s, ST_NONE, "Config CRC", "%04X %s (%u bytes)", fi->wifi_crc_stored, fi->wifi_crc_ok ? "ok" : "BAD",
           fi->wifi_len);
    if (fi->dsi_family_fw)
        sec_kv(s, ST_NONE, "Wi-Fi board", "%u = %s (flash %02X)", fi->wifi_board, dm_wifi_board_name(fi->wifi_board),
               fi->wifi_flash);
    for (int i = 0; i < fi->n_ap; i++)
    {
        const dm_ap_slot *a = &fi->ap[i];
        char key[16];
        phrase(key, sizeof(key), "WFC slot %d", i + 1);
        if (!a->configured)
        {
            sec_kv(s, ST_NONE, key, "not configured");
            continue;
        }
        char ip[20], dns[20];
        fmt_ip(ip, sizeof(ip), a->ip, privacy);
        fmt_ip(dns, sizeof(dns), a->dns1, privacy);
        sec_kv(s, a->crc_ok ? ST_NONE : ST_WARN, key, "\"%s\" %s", privacy ? "(hidden)" : a->ssid, security_name(a));
        sec_note(s, "IP %s DNS %s MTU %u%s", ip, dns, a->mtu ? a->mtu : 1500, a->crc_ok ? "" : " CRC BAD");
    }
}
