// DS Medic - Repair Mode: sets the clock.
//
// The user picks the date and time. It is written, read back and watched for
// a second; when it does not keep counting, the old settings are put back.
// SPDX-License-Identifier: MIT
#include "repairmode.h"
#include "lang.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static bool rtc_read(dm_rtc_sample *o)
{
    dm_arm7_info a7;
    memset(o, 0, sizeof(*o));
    if (!plat_arm7(DM_CMD_RTC, 0, &a7))
        return false;
    o->ok = a7.rtc_ok;
    o->stat1 = a7.rtc_stat1;
    o->stat2 = a7.rtc_stat2;
    memcpy(o->dt, a7.rtc_dt, 7);
    o->t_us = dm_time_us();
    return o->ok;
}

static uint8_t bcd(int v)
{
    return (uint8_t)(((v / 10) << 4) | (v % 10));
}

// Puts the clock back as it was in *cur (moved on by the time since).
static bool rtc_restore(const dm_rtc_sample *cur)
{
    uint8_t old[9];
    old[0] = (uint8_t)(cur->stat1 & 0x0E);
    old[1] = cur->stat2;
    dm_datetime cd;
    bool valid = dm_rtc_to_datetime(cur, &cd);
    int64_t want = 0;
    memcpy(old + 2, cur->dt, 7);
    if (valid)
    {
        want = cd.unix_time + (int64_t)((dm_time_us() - cur->t_us) / 1000000);
        int y, mo, d, hh, mi, ss;
        dm_civil_from_unix(want, &y, &mo, &d, &hh, &mi, &ss);
        if (dm_rtc_encode(y, mo, d, hh, mi, ss, old + 2) && !(cur->stat1 & 0x02))
            old[6] = (uint8_t)(bcd(hh % 12) | (hh >= 12 ? 0x40 : 0)); // 12-hour mode
        else if (y < 2000 || y > 2099)
            memcpy(old + 2, cur->dt, 7);
    }
    dm_arm7_info out;
    if (!plat_rtc_write(old, false, &out) || !out.rtc_ok)
        return false;
    if ((out.rtc_stat1 & 0x0E) != old[0] || out.rtc_stat2 != old[1])
        return false;
    if (!valid)
        return memcmp(out.rtc_dt, old + 2, 7) == 0;
    dm_rtc_sample s;
    memset(&s, 0, sizeof(s));
    s.ok = true;
    s.stat1 = out.rtc_stat1;
    s.stat2 = out.rtc_stat2;
    memcpy(s.dt, out.rtc_dt, 7);
    dm_datetime sd;
    return dm_rtc_to_datetime(&s, &sd) && sd.unix_time >= want - 1 && sd.unix_time <= want + 2;
}

static void build_date(int *y, int *m, int *d)
{
    static const char mon[] = "JanFebMarAprMayJunJulAugSepOctNovDec";
    const char *s = __DATE__;
    *m = 1;
    for (int i = 0; i < 12; i++)
        if (strncmp(s, mon + i * 3, 3) == 0)
            *m = i + 1;
    *d = atoi(s + 4);
    *y = atoi(s + 7);
}

// Date/time editor. Returns false when cancelled.
static bool clock_editor(int v[5], const char *note)
{
    static const int lo[5] = { 2000, 1, 1, 0, 0 }, hi[5] = { 2099, 12, 31, 23, 59 };
    static const int fx[5] = { 22, 84, 134, 184, 220 }, fw[5] = { 52, 32, 32, 32, 32 };
    static const char *const names[5] = { "Year", "Month", "Day", "Hour", "Minute" };
    int f = 0;
    bool redraw = true;
    wait_release();
    for (;;)
    {
        int dmax = dm_days_in_month(v[0], v[1]);
        if (v[2] > dmax)
            v[2] = dmax;
        if (redraw)
        {
            top_header();
            ui_round_rect(SCR_TOP, 6, 58, SCR_W - 12, 130, C_PANEL);
            ui_text(SCR_TOP, &font_bold, 12, 61, C_ACC_L, "Set the clock");
            dm_rtc_sample now;
            char b[64];
            dm_datetime dn;
            if (rtc_read(&now) && dm_rtc_to_datetime(&now, &dn))
                phrase(b, sizeof(b), "The clock shows: %04d-%02d-%02d %02d:%02d", dn.year, dn.mon, dn.day, dn.hour,
                       dn.min);
            else
                phrase(b, sizeof(b), "The clock shows: an invalid date");
            ui_text(SCR_TOP, &font_small, 12, 80, C_DIM, b);
            draw_wrapped(SCR_TOP, 12, 98, 38, 4, C_TEXT, note);
            draw_wrapped(SCR_TOP, 12, 150, 38, 3, C_DIM,
                         "Use local time. Seconds start from 0 when you press A.");

            ui_clear(SCR_BOT, C_BG);
            bot_title("Set the clock", names[f]);
            ui_text_center(SCR_BOT, &font_small, SCR_W / 2, 26, C_DIM, "Year      Month  Day     Hour   Min");
            for (int i = 0; i < 5; i++)
            {
                bool on = i == f;
                ui_round_rect(SCR_BOT, fx[i], 58, fw[i], 26, on ? C_ACC : C_PANEL2);
                char n[8];
                snprintf(n, sizeof(n), i == 0 ? "%04d" : "%02d", v[i]);
                ui_text_center(SCR_BOT, &font_bold, fx[i] + fw[i] / 2, 64, on ? C_BLACK : C_TEXT, n);
                if (on)
                {
                    bot_button(fx[i], 38, fw[i], 18, "+", false);
                    bot_button(fx[i], 86, fw[i], 18, "-", false);
                }
            }
            ui_text(SCR_BOT, &font_bold, 76, 64, C_DIM, "-");
            ui_text(SCR_BOT, &font_bold, 124, 64, C_DIM, "-");
            ui_text(SCR_BOT, &font_bold, 214, 64, C_DIM, ":");
            bot_button(14, 146, 108, 28, "A: OK", true);
            bot_button(134, 146, 108, 28, "B: Cancel", false);
            bot_footer(G_UP G_DOWN ": change  " G_LEFT G_RIGHT ": move  A: OK  B: cancel");
            plat_snapshot("clock editor");
            redraw = false;
        }
        top_refresh();
        plat_frame();
        const plat_input *in = plat_in();
        int delta = 0;
        if (in->repeat & K_UP)
            delta = 1;
        if (in->repeat & K_DOWN)
            delta = -1;
        if (in->repeat & K_RIGHT)
        {
            f = (f + 1) % 5;
            redraw = true;
        }
        if (in->repeat & K_LEFT)
        {
            f = (f + 4) % 5;
            redraw = true;
        }
        if (in->down & K_TOUCH)
        {
            for (int i = 0; i < 5; i++)
                if (in->px >= fx[i] && in->px < fx[i] + fw[i])
                {
                    if (in->py >= 58 && in->py < 84 && f != i)
                    {
                        f = i;
                        redraw = true;
                    }
                    else if (i == f && in->py >= 38 && in->py < 56)
                        delta = 1;
                    else if (i == f && in->py >= 86 && in->py < 104)
                        delta = -1;
                }
        }
        if (delta)
        {
            int top = f == 2 ? dm_days_in_month(v[0], v[1]) : hi[f];
            v[f] += delta;
            if (v[f] > top)
                v[f] = lo[f];
            if (v[f] < lo[f])
                v[f] = top;
            redraw = true;
        }
        if ((in->down & K_A) || hit(14, 146, 108, 28))
        {
            wait_release();
            return true;
        }
        if ((in->down & K_B) || hit(134, 146, 108, 28))
        {
            wait_release();
            return false;
        }
    }
}

void fix_run_clock(const fix_item *it)
{
    dm_rtc_sample cur;
    if (!rtc_read(&cur))
    {
        fix_refused(it, "The clock chip does not answer.");
        return;
    }
    int v[5], by, bm, bd, ss = 0;
    build_date(&by, &bm, &bd);
    const char *note;
    dm_datetime dt;
    if (dm_rtc_to_datetime(&cur, &dt) && dt.year >= by - 1)
    {
        v[0] = dt.year, v[1] = dt.mon, v[2] = dt.day, v[3] = dt.hour, v[4] = dt.min;
        note = "Starts from the time the clock shows now.";
    }
    else if (A.net_unix > 0)
    {
        int64_t t = A.net_unix + (int64_t)((dm_time_us() - A.net_unix_at_us) / 1000000);
        dm_civil_from_unix(t, &v[0], &v[1], &v[2], &v[3], &v[4], &ss);
        note = "Starts from internet time, which is UTC: add or take away the hours of your time zone.";
    }
    else
    {
        v[0] = by, v[1] = bm, v[2] = bd, v[3] = 12, v[4] = 0;
        note = "Starts from the date DS Medic was built: change it to today's date and time.";
    }
    v[0] = DM_CLAMP(v[0], 2000, 2099);
    if (!clock_editor(v, note))
    {
        msg_box("Clock not changed", "Nothing was changed.");
        return;
    }
    char t[420];
    phrase(t, sizeof(t),
           "Set the clock to %04d-%02d-%02d %02d:%02d?\n\nThe current clock settings are kept and put back if the "
           "clock does not read back correctly afterwards.",
           v[0], v[1], v[2], v[3], v[4]);
    if (!ask_yes_no("Set the clock", t, "Set clock", "Cancel"))
    {
        msg_box("Clock not changed", "Nothing was changed.");
        return;
    }
    rtc_read(&cur); // as fresh as possible, for putting it back
    uint8_t data[9];
    data[0] = (uint8_t)(0x02 | (cur.stat1 & 0x0C)); // 24-hour mode, keep the general purpose bits
    data[1] = (uint8_t)(cur.stat2 & 0x7F);           // test mode off
    dm_rtc_encode(v[0], v[1], v[2], v[3], v[4], 0, data + 2);
    bool reset = (cur.stat1 & 0xC0) != 0; // power-loss flags: the chip needs a reset
    int64_t want = dm_unix_from_civil(v[0], v[1], v[2], v[3], v[4], 0);

    char err[120] = "";
    dm_arm7_info out;
    plat_critical(true);
    work_begin_repair("Setting the clock", "Writing the new date and time...");
    bool ok = plat_rtc_write(data, reset, &out) && out.rtc_ok;
    if (!ok)
        dm_strlcpy(err, "The clock chip did not answer.", sizeof(err));
    dm_rtc_sample a, b;
    memset(&a, 0, sizeof(a));
    dm_datetime da, db;
    if (ok)
    {
        a.ok = true;
        a.stat1 = out.rtc_stat1;
        a.stat2 = out.rtc_stat2;
        memcpy(a.dt, out.rtc_dt, 7);
        a.t_us = dm_time_us();
        if (!dm_rtc_to_datetime(&a, &da))
            dm_strlcpy(err, "The clock reads back an invalid date.", sizeof(err));
        else if (da.unix_time < want || da.unix_time > want + 2)
            dm_strlcpy(err, "The clock reads back a different date or time.", sizeof(err));
        else if (!(a.stat1 & 0x02) || (a.stat2 & 0x80))
            dm_strlcpy(err, "The clock's settings did not read back correctly.", sizeof(err));
        ok = !err[0];
    }
    if (ok)
    {
        // It has to keep counting.
        uint64_t t0 = dm_time_us();
        while (dm_time_us() - t0 < 1600000)
            work_tick((int)((dm_time_us() - t0) * 100 / 1600000), "Checking that the clock keeps counting...");
        if (!rtc_read(&b) || !dm_rtc_to_datetime(&b, &db) || db.unix_time - da.unix_time < 1 ||
            db.unix_time - da.unix_time > 3)
        {
            dm_strlcpy(err, "The clock does not keep counting after it was set.", sizeof(err));
            ok = false;
        }
    }
    bool restored = false;
    if (!ok)
    {
        work_tick(-1, "Putting the old clock settings back...");
        restored = rtc_restore(&cur);
    }
    work_end();
    if (ok)
        repair_log(ST_PASS, "%s: clock set to %04d-%02d-%02d %02d:%02d and checked", it->title, v[0], v[1], v[2],
                   v[3], v[4]);
    else if (restored)
        repair_log(ST_WARN, "%s: setting the clock failed (%s); old settings put back", it->title, err);
    else
        repair_log(ST_FAIL, "%s: setting the clock failed (%s) and the old settings could not be put back",
                   it->title, err);
    plat_critical(false);
    if (ok)
    {
        fix_list_done(it, "The clock was set, read back and checked that it keeps counting.");
        phrase(t, sizeof(t),
               "The clock now shows %04d-%02d-%02d %02d:%02d and keeps counting (checked).%s", v[0], v[1], v[2],
               v[3], v[4],
               (a.stat1 & 0x40) ? "\n\nThe low-voltage flag came back: the battery may be weak." : "");
        result_box(ST_PASS, "Clock set", t);
        fix_look_again(it);
    }
    else if (restored)
    {
        phrase(t, sizeof(t),
               "%s\n\nDS Medic put the old clock settings back (checked). A clock that does not keep a new time "
               "usually has a hardware fault.",
               err);
        result_box(ST_WARN, "Failed - put back", t);
    }
    else
    {
        phrase(t, sizeof(t),
               "%s\n\nThe old settings could not be put back either. Set the date and time in System Settings.",
               err);
        result_box(ST_FAIL, "Clock not set", t);
    }
}
