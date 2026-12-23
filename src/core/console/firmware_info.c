// DS Medic - the firmware chip's contents as lines for System Info: the user's
// settings and the saved internet connections.
// SPDX-License-Identifier: MIT
#include "firmware.h"
#include "lang.h"

#include <stdio.h>
#include <string.h>

static int abs_i(int v)
{
    return v < 0 ? -v : v;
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
