// DS Medic - checks the firmware chip's contents: checksums, the two copies of
// the user's settings, the touch screen calibration.
// SPDX-License-Identifier: MIT
#include "firmware.h"
#include "lang.h"

int dm_fw_calibration_quality(const dm_user_settings *u, char *why, size_t whylen)
{
    if (whylen)
        why[0] = '\0';
    if ((u->cal_adc_x1 == 0 && u->cal_adc_x2 == 0) || (u->cal_adc_x1 == 0xFFFF && u->cal_adc_x2 == 0xFFFF))
    {
        phrase(why, whylen, "there is none");
        return 2;
    }
    if (u->cal_adc_x1 > 4095 || u->cal_adc_x2 > 4095 || u->cal_adc_y1 > 4095 || u->cal_adc_y2 > 4095)
    {
        phrase(why, whylen, "it has readings beyond 12 bits");
        return 2;
    }
    // GBATEK, "DS Touch Screen Controller", has the formula:
    //   scr.x = (adc.x-adc.x1) * (scr.x2-scr.x1) / (adc.x2-adc.x1) + (scr.x1-1)
    // The second point has to be further right and further down than the first.
    int dpx = (int)u->cal_px2 - u->cal_px1, dpy = (int)u->cal_py2 - u->cal_py1;
    int dax = (int)u->cal_adc_x2 - u->cal_adc_x1, day = (int)u->cal_adc_y2 - u->cal_adc_y1;
    if (dpx <= 0 || dpy <= 0 || dax <= 0 || day <= 0 || u->cal_py2 > 192)
    {
        phrase(why, whylen, "its two points are the wrong way round");
        return 2;
    }
    // The controller reads 0 to 4095. Pixels that would need more or less than
    // that cannot be touched.
    int lost = 0;
    for (int x = 0; x < 256; x++)
    {
        int adc = u->cal_adc_x1 + (x - (u->cal_px1 - 1)) * dax / dpx;
        lost += adc < 0 || adc > 4095;
    }
    for (int y = 0; y < 192; y++)
    {
        int adc = u->cal_adc_y1 + (y - (u->cal_py1 - 1)) * day / dpy;
        lost += adc < 0 || adc > 4095;
    }
    if (lost > 8) // a few at the edge do not matter
    {
        phrase(why, whylen, "it leaves part of the screen out of reach");
        return 1;
    }
    return 0;
}

void dm_fw_check(const dm_fw_info *fi, dm_section *s)
{
    if (!fi->valid)
    {
        sec_fail(s, "Firmware header unreadable or blank");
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
        sec_kv(s, ST_NONE, k == 0 ? "Copy A" : "Copy B", "%s, count %u, CRC %04X%s",
               c->present ? (c->crc_ok ? "valid" : "CORRUPT") : "blank", c->counter & 0x7F, c->crc_stored,
               c->crc_ok ? "" : " (bad)");
    }
    if (fi->copy[0].crc_ok && fi->copy[1].crc_ok)
        sec_pass(s, "Both settings copies are intact");
    else if (fi->active >= 0)
    {
        sec_warn(s, "One settings copy is damaged");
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
        sec_warn(s, "Both user settings copies are corrupt");
        if (is_3ds)
            sec_note(s, "Only DS games use these settings.");
        else
            sec_note(s, "Only DS games use these settings. A DSi writes them anew when its own menu starts: one copy at "
                        "each start.");
    }
    else
    {
        sec_fail(s, "Both user settings copies are corrupt");
        sec_note(s, "The DS asks for its language, your name, the date and the touch calibration at its next start.");
    }
    if (fi->active >= 0)
    {
        const dm_us_copy *c = &fi->copy[fi->active];
        if (c->ext_present && !c->ext_crc_ok)
            sec_warn(s, "Extended (language) settings checksum bad");
        if (fi->us.settings_lost && !dsi)
            sec_warn(s, "'Settings lost' flag is set (prompt at boot)");
        else if (!dsi && (!fi->us.userinfo_ok || !fi->us.language_ok))
            sec_info(s, "First-time setup not finished: the DS asks for it when it starts");
    }

    // Wi-Fi calibration data
    sec_head(s, "Wi-Fi calibration block");
    if (fi->wifi_crc_ok)
        sec_pass(s, "Wi-Fi config checksum OK (%u bytes)", fi->wifi_len);
    else if (fi->dsi_family_fw)
        sec_warn(s, "Wi-Fi config checksum mismatch (%04X vs %04X)", fi->wifi_crc_stored, fi->wifi_crc_calc);
    else
    {
        sec_fail(s, "Wi-Fi config checksum mismatch (%04X vs %04X)", fi->wifi_crc_stored, fi->wifi_crc_calc);
        sec_note(s, "Wireless may fail. Firmware may be damaged.");
    }
    if (dm_all_bytes(fi->mac, 6, 0x00) || dm_all_bytes(fi->mac, 6, 0xFF))
        sec_fail(s, "MAC address is blank");
    else if (fi->mac[0] & 1)
        sec_warn(s, "MAC address is a multicast address (odd)");
    else
        sec_pass(s, "MAC address present");
    if ((fi->channels & 0x7FFE) == 0)
        sec_warn(s, "No Wi-Fi channels enabled in firmware");

    int bad_ap = 0, used_ap = 0;
    for (int i = 0; i < fi->n_ap; i++)
    {
        if (!fi->ap[i].configured)
            continue;
        used_ap++;
        if (!fi->ap[i].crc_ok || (fi->ap[i].extended && !fi->ap[i].ext_crc_ok))
        {
            bad_ap++;
            sec_warn(s, "Connection slot %d checksum mismatch", i + 1);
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
        sec_pass(s, "The stored touch calibration can work");
    else
    {
        sec_add(s, q == 1 ? ST_WARN : ST_FAIL, LN_TEXT, "Stored touch calibration: %s", why);
        sec_note(s, "Recalibrate: System Settings > Touch Screen.");
    }

    if (fi->flashme)
        sec_info(s, "FlashMe custom firmware detected");
    if (fi->generated_by_emulator)
        sec_info(s, "Firmware ID 'MELN': emulator-generated image");
}
