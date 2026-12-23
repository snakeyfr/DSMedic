// DS Medic - checks the firmware chip's contents: checksums, the two copies of
// the user's settings, the touch screen calibration.
// SPDX-License-Identifier: MIT
#include "firmware.h"
#include "lang.h"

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
    if (dm_all_bytes(fi->mac, 6, 0x00) || dm_all_bytes(fi->mac, 6, 0xFF))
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
