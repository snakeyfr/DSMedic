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

static void sample_from(const dm_arm7_info *a7, dm_rtc_sample *o)
{
    memset(o, 0, sizeof(*o));
    o->ok = a7->rtc_ok;
    o->stat1 = a7->rtc_stat1;
    o->stat2 = a7->rtc_stat2;
    memcpy(o->dt, a7->rtc_dt, 7);
    o->t_us = dm_time_us();
}

static bool rtc_read(dm_rtc_sample *o)
{
    dm_arm7_info a7;
    memset(o, 0, sizeof(*o));
    if (!plat_arm7(DM_CMD_RTC, 0, &a7))
        return false;
    sample_from(&a7, o);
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
    sample_from(&out, &s);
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

// ---------------------------------------------------------------------------
// the editor: year, month, day, hour, minute

#define FIELDS 5
static const int k_x[FIELDS] = { 12, 83, 127, 171, 210 }, k_w[FIELDS] = { 63, 36, 36, 33, 33 };
static const char *const k_names[FIELDS] = { "Year", "Month", "Day", "Hour", "Minute" };

static void draw_top(const char *note)
{
    char b[64], t[300];
    dm_rtc_sample now;
    dm_datetime dn;
    if (rtc_read(&now) && dm_rtc_to_datetime(&now, &dn))
        phrase(b, sizeof(b), "The clock shows: %04d-%02d-%02d %02d:%02d", dn.year, dn.mon, dn.day, dn.hour, dn.min);
    else
        phrase(b, sizeof(b), "The clock shows: an invalid date");
    phrase(t, sizeof(t), "%s\n\n%s\n\n%s", b, note, "Use local time. Seconds start from 0 when you press A.");
    top_describe("Repair Mode", ICO_CLOCK, "Set the clock", t, -1);
}

static const page_button k_buttons[] = { { K_B, "Cancel", false }, { K_A, "OK", true } };

#define FIELD_Y 74
#define FIELD_H 34
#define STEP_H 24 // + and -
#define PLUS_Y (FIELD_Y - STEP_H - 5)
#define MINUS_Y (FIELD_Y + FIELD_H + 5)

static void draw_fields(const int v[FIELDS], int chosen)
{
    bot_page();
    ui_card(SCR_BOT, 5, 5, SCR_W - 10, FOOT_Y - 9);
    for (int i = 0; i < FIELDS; i++)
    {
        const bool on = i == chosen;
        char n[8];
        ui_text_center(SCR_BOT, &font_small, k_x[i] + k_w[i] / 2, 18, on ? C_ACC_L : C_DIM, i == 4 ? "Min" : k_names[i]);
        ui_round(SCR_BOT, k_x[i], FIELD_Y, k_w[i], FIELD_H, 7, on ? C_ACC : C_PANEL2);
        snprintf(n, sizeof(n), i == 0 ? "%04d" : "%02d", v[i]);
        ui_text_center(SCR_BOT, &font_big, k_x[i] + k_w[i] / 2, ui_middle(&font_big, FIELD_Y, FIELD_H),
                       on ? C_ON_ACC : C_TEXT, n);
        if (!on)
            continue;
        button_draw(k_x[i], PLUS_Y, k_w[i], STEP_H, NULL, "+", false);
        button_draw(k_x[i], MINUS_Y, k_w[i], STEP_H, NULL, "-", false);
    }
    static const char *const k_between[FIELDS - 1] = { "-", "-", " ", ":" }; // 2026-12-28 12:00
    for (int i = 0; i < FIELDS - 1; i++)
        ui_text_center(SCR_BOT, &font_bold, (k_x[i] + k_w[i] + k_x[i + 1]) / 2, ui_middle(&font_bold, FIELD_Y, FIELD_H),
                       C_DIM, k_between[i]);
    buttons_draw(k_buttons, DM_ARRAY_LEN(k_buttons));
}

// What the user does to the fields: a touch on one chooses it, + and - change it.
static int edit_step(const plat_input *in, int *chosen)
{
    if (in->repeat & K_UP)
        return 1;
    if (in->repeat & K_DOWN)
        return -1;
    if (in->repeat & K_RIGHT)
        *chosen = (*chosen + 1) % FIELDS;
    if (in->repeat & K_LEFT)
        *chosen = (*chosen + FIELDS - 1) % FIELDS;
    if (!(in->down & K_TOUCH))
        return 0;
    for (int i = 0; i < FIELDS; i++)
    {
        if (in->px < k_x[i] || in->px >= k_x[i] + k_w[i])
            continue;
        if (i == *chosen && in->py >= PLUS_Y && in->py < PLUS_Y + STEP_H)
            return 1;
        if (i == *chosen && in->py >= MINUS_Y && in->py < MINUS_Y + STEP_H)
            return -1;
        if (in->py >= FIELD_Y && in->py < FIELD_Y + FIELD_H)
            *chosen = i;
    }
    return 0;
}

static void change(int v[FIELDS], int i, int by)
{
    static const int lo[FIELDS] = { 2000, 1, 1, 0, 0 }, hi[FIELDS] = { 2099, 12, 31, 23, 59 };
    const int top = i == 2 ? dm_days_in_month(v[0], v[1]) : hi[i];
    v[i] += by;
    if (v[i] > top)
        v[i] = lo[i];
    if (v[i] < lo[i])
        v[i] = top;
    v[2] = DM_MIN(v[2], dm_days_in_month(v[0], v[1])); // the 31st in a month that has 30 days
}

// Returns false when cancelled.
static bool clock_editor(int v[FIELDS], const char *note)
{
    int chosen = 0, drawn = -1;
    v[2] = DM_MIN(v[2], dm_days_in_month(v[0], v[1]));
    wait_release();
    for (;;)
    {
        if (drawn != chosen)
        {
            draw_top(note);
            draw_fields(v, chosen);
            plat_snapshot("clock editor");
            drawn = chosen;
        }
        top_refresh();
        plat_frame();
        const plat_input *in = plat_in();
        const int by = edit_step(in, &chosen);
        if (by)
        {
            change(v, chosen, by);
            drawn = -1;
        }
        const uint32_t key = buttons_input(k_buttons, DM_ARRAY_LEN(k_buttons));
        if (key)
        {
            wait_release();
            return key == K_A;
        }
    }
}

// Where the editor starts: at the time that the clock shows, or at internet
// time, or at the day DS Medic was built. Returns what the user has to know.
static const char *start_value(const dm_rtc_sample *cur, int v[FIELDS])
{
    int year, month, day, sec;
    build_date(&year, &month, &day);
    dm_datetime dt;
    if (dm_rtc_to_datetime(cur, &dt) && dt.year >= year - 1)
    {
        v[0] = DM_CLAMP(dt.year, 2000, 2099);
        v[1] = dt.mon, v[2] = dt.day, v[3] = dt.hour, v[4] = dt.min;
        return "Starts from the time the clock shows now.";
    }
    if (A.net_unix > 0)
    {
        const int64_t t = A.net_unix + (int64_t)((dm_time_us() - A.net_unix_at_us) / 1000000);
        dm_civil_from_unix(t, &v[0], &v[1], &v[2], &v[3], &v[4], &sec);
        v[0] = DM_CLAMP(v[0], 2000, 2099);
        return "Starts from internet time, which is UTC: add or take away the hours of your time zone.";
    }
    v[0] = year, v[1] = month, v[2] = day, v[3] = 12, v[4] = 0;
    return "Starts from the date DS Medic was built: change it to today's date and time.";
}

static bool ask_for_time(const dm_rtc_sample *cur, int v[FIELDS])
{
    const char *note = start_value(cur, v);
    if (clock_editor(v, note))
    {
        char t[420];
        phrase(t, sizeof(t),
               "Set the clock to %04d-%02d-%02d %02d:%02d?\n\nThe current clock settings are kept and put back if the "
               "clock does not read back correctly afterwards.",
               v[0], v[1], v[2], v[3], v[4]);
        if (ask_yes_no("Set the clock", t, "Set clock", "Cancel"))
            return true;
    }
    msg_box("Clock not changed", "Nothing was changed.");
    return false;
}

// ---------------------------------------------------------------------------
// setting it

// Writes the time and reads it back. NULL, or what went wrong.
static const char *write_time(const dm_rtc_sample *old, const int v[FIELDS], dm_rtc_sample *now)
{
    uint8_t data[9];
    data[0] = (uint8_t)(0x02 | (old->stat1 & 0x0C)); // 24-hour mode, keep the general purpose bits
    data[1] = (uint8_t)(old->stat2 & 0x7F);          // test mode off
    dm_rtc_encode(v[0], v[1], v[2], v[3], v[4], 0, data + 2);
    const bool reset = (old->stat1 & 0xC0) != 0; // power-loss flags: the chip needs a reset
    dm_arm7_info out;
    if (!plat_rtc_write(data, reset, &out) || !out.rtc_ok)
        return "The clock chip did not answer.";
    sample_from(&out, now);
    dm_datetime t;
    const int64_t want = dm_unix_from_civil(v[0], v[1], v[2], v[3], v[4], 0);
    if (!dm_rtc_to_datetime(now, &t))
        return "The clock reads back an invalid date.";
    if (t.unix_time < want || t.unix_time > want + 2)
        return "The clock reads back a different date or time.";
    if (!(now->stat1 & 0x02) || (now->stat2 & 0x80))
        return "The clock's settings did not read back correctly.";
    return NULL;
}

static bool keeps_counting(const dm_rtc_sample *since)
{
    const uint64_t start = dm_time_us(), wait = 1600000;
    while (dm_time_us() - start < wait)
        work_tick((int)((dm_time_us() - start) * 100 / wait), "Checking that the clock keeps counting...");
    dm_rtc_sample now;
    dm_datetime a, b;
    if (!rtc_read(&now) || !dm_rtc_to_datetime(since, &a) || !dm_rtc_to_datetime(&now, &b))
        return false;
    return b.unix_time - a.unix_time >= 1 && b.unix_time - a.unix_time <= 3;
}

static void tell_set(const fix_item *it, const int v[FIELDS], bool low_power)
{
    fix_list_done(it, "The clock was set, read back and checked that it keeps counting.");
    char t[420];
    phrase(t, sizeof(t), "The clock now shows %04d-%02d-%02d %02d:%02d and keeps counting (checked).%s", v[0], v[1], v[2],
           v[3], v[4], low_power ? "\n\nThe chip reports low power again (BLD flag)." : "");
    result_box(ST_PASS, "Clock set", t);
    fix_look_again(it);
}

static void tell_not_set(const char *error, bool restored)
{
    char t[420];
    if (restored)
        phrase(t, sizeof(t),
               "%s\n\nDS Medic put the old clock settings back (checked). A clock that does not keep a new time "
               "has a hardware fault.",
               error);
    else
        phrase(t, sizeof(t),
               "%s\n\nThe old settings could not be put back either. Set the date and time in System Settings.", error);
    result_box(restored ? ST_WARN : ST_FAIL, restored ? "Failed - put back" : "Clock not set", t);
}

void fix_run_clock(const fix_item *it)
{
    dm_rtc_sample old, now;
    int v[FIELDS];
    if (!rtc_read(&old))
    {
        fix_refused(it, "The clock chip does not answer.");
        return;
    }
    if (!ask_for_time(&old, v))
        return;
    rtc_read(&old); // as fresh as possible, for putting it back

    bool restored = false;
    plat_critical(true);
    work_begin_repair("Setting the clock", "Writing the new date and time...");
    const char *error = write_time(&old, v, &now);
    if (!error && !keeps_counting(&now))
        error = "The clock does not keep counting after it was set.";
    if (error)
    {
        work_tick(-1, "Putting the old clock settings back...");
        restored = rtc_restore(&old);
    }
    work_end();
    if (!error)
        repair_log(ST_PASS, "%s: clock set to %04d-%02d-%02d %02d:%02d and checked", it->title, v[0], v[1], v[2], v[3], v[4]);
    else if (restored)
        repair_log(ST_WARN, "%s: setting the clock failed (%s); old settings put back", it->title, error);
    else
        repair_log(ST_FAIL, "%s: setting the clock failed (%s) and the old settings could not be put back", it->title, error);
    plat_critical(false);
    if (error)
        tell_not_set(error, restored);
    else
        tell_set(it, v, (now.stat1 & 0x40) != 0);
}
