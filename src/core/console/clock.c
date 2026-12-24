// DS Medic - the clock chip: date and time, and whether it runs.
//
// The chip is a Seiko S-35180 (DS) or S-35199A01 (DSi). Its registers are in
// GBATEK, "DS Real-Time Clock (RTC)". What its two warning flags mean is in the
// data sheets of its sister chips, for example
// https://www.ablic.com/en/doc/datasheet/real_time_clock/S35390A_E.pdf
// SPDX-License-Identifier: MIT
#include "clock.h"
#include "lang.h"

#include <stdio.h>

#include "console.h"

int64_t dm_unix_from_civil(int y, int m, int d, int hh, int mm, int ss)
{
    // Howard Hinnant's days_from_civil
    y -= m <= 2;
    int64_t era = (y >= 0 ? y : y - 399) / 400;
    int64_t yoe = y - era * 400;
    int64_t doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
    int64_t doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    int64_t days = era * 146097 + doe - 719468;
    return days * 86400 + hh * 3600 + mm * 60 + ss;
}

int dm_weekday_from_civil(int y, int m, int d)
{
    int64_t days = dm_unix_from_civil(y, m, d, 0, 0, 0) / 86400;
    return (int)((days % 7 + 11) % 7); // 1970-01-01 was a Thursday
}

void dm_civil_from_unix(int64_t t, int *y, int *m, int *d, int *hh, int *mm, int *ss)
{
    // Howard Hinnant's civil_from_days
    int64_t days = t / 86400, rem = t % 86400;
    if (rem < 0)
    {
        rem += 86400;
        days--;
    }
    *hh = (int)(rem / 3600);
    *mm = (int)(rem % 3600 / 60);
    *ss = (int)(rem % 60);
    days += 719468;
    int64_t era = (days >= 0 ? days : days - 146096) / 146097;
    int64_t doe = days - era * 146097;
    int64_t yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
    int64_t doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
    int64_t mp = (5 * doy + 2) / 153;
    int64_t mon = mp < 10 ? mp + 3 : mp - 9;
    *d = (int)(doy - (153 * mp + 2) / 5 + 1);
    *m = (int)mon;
    *y = (int)(yoe + era * 400 + (mon <= 2));
}

int dm_days_in_month(int y, int m)
{
    static const int mdays[12] = { 31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31 };
    if (m < 1 || m > 12)
        return 0;
    if (m == 2 && ((y % 4 == 0 && y % 100 != 0) || y % 400 == 0))
        return 29;
    return mdays[m - 1];
}

static uint8_t to_bcd(int v)
{
    return (uint8_t)(((v / 10) << 4) | (v % 10));
}

bool dm_rtc_encode(int y, int mo, int d, int hh, int mi, int ss, uint8_t dt[7])
{
    if (y < 2000 || y > 2099 || mo < 1 || mo > 12 || d < 1 || d > dm_days_in_month(y, mo) || hh < 0 || hh > 23 ||
        mi < 0 || mi > 59 || ss < 0 || ss > 59)
        return false;
    dt[0] = to_bcd(y - 2000);
    dt[1] = to_bcd(mo);
    dt[2] = to_bcd(d);
    dt[3] = (uint8_t)dm_weekday_from_civil(y, mo, d);
    dt[4] = to_bcd(hh); // 24-hour mode, written like libnds does (the chip adds the PM flag itself)
    dt[5] = to_bcd(mi);
    dt[6] = to_bcd(ss);
    return true;
}

bool dm_rtc_to_datetime(const dm_rtc_sample *s, dm_datetime *d)
{
    memset(d, 0, sizeof(*d));
    if (!s->ok)
        return false;
    dm_rtc_decode_datetime(s->dt, &d->year, &d->mon, &d->day, &d->wday, &d->hour, &d->min, &d->sec, &d->valid);
    // 12-hour mode: hour 0-11 + PM flag
    if (d->valid && !(s->stat1 & 2) && (s->dt[4] & 0x40))
        d->hour = (d->hour % 12) + 12;
    static const int mdays[12] = { 31, 29, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31 };
    if (d->valid && d->day > mdays[d->mon - 1])
        d->valid = false;
    if (d->valid && d->mon == 2 && d->day == 29 && (d->year % 4) != 0)
        d->valid = false;
    if (d->valid)
        d->unix_time = dm_unix_from_civil(d->year, d->mon, d->day, d->hour, d->min, d->sec);
    return d->valid;
}

void dm_rtc_check(const dm_rtc_sample *a, const dm_rtc_sample *b, int64_t net_unix, int build_year, dm_section *s)
{
    if (!a->ok)
    {
        sec_fail(s, "The clock chip does not respond");
        return;
    }
    dm_datetime da, db;
    bool va = dm_rtc_to_datetime(a, &da);
    if (!va)
    {
        sec_fail(s, "The clock holds an impossible date or time");
        sec_note(s, "Raw: %02X %02X %02X %02X %02X %02X %02X", a->dt[0], a->dt[1], a->dt[2], a->dt[3], a->dt[4],
                 a->dt[5], a->dt[6]);
        sec_note(s, "Set the date in System Settings.");
    }
    else
    {
        sec_pass(s, "Date/time valid: %04d-%02d-%02d %02d:%02d:%02d", da.year, da.mon, da.day, da.hour, da.min, da.sec);
        if (da.year == 2000 && da.mon == 1 && da.day == 1)
        {
            sec_warn(s, "The clock was reset (it shows 2000-01-01)");
            sec_note(s, "It starts there after it had no power. Set the date and time in System Settings.");
        }
        else
        {
            if (build_year && da.year < build_year)
            {
                sec_warn(s, "The clock is set to %d, before this DS Medic was made", da.year);
                sec_note(s, "Set the date and time in System Settings.");
            }
            if (dm_weekday_from_civil(da.year, da.mon, da.day) != da.wday) // the chip only counts it, 0 = Sunday
                sec_info(s, "Stored weekday (%s) does not match the date", dm_weekday_name(da.wday));
        }
    }
    if (a->stat1 & 0x80)
        sec_warn(s, "The clock chip had no power and was reset (POC flag)");
    if (a->stat1 & 0x40)
        sec_warn(s, "The clock chip's power was too low for a while (BLD flag)");
    if (a->stat2 & 0x80)
        sec_warn(s, "The clock chip is in its test mode");
    sec_kv(s, ST_NONE, "Clock mode", "%s", (a->stat1 & 2) ? N_("24-hour") : N_("12-hour"));

    if (b && b->ok && va)
    {
        bool vb = dm_rtc_to_datetime(b, &db);
        int64_t rtc_dt = vb ? db.unix_time - da.unix_time : 0;
        int64_t cpu_ms = (int64_t)((b->t_us - a->t_us) / 1000);
        if (!vb)
            sec_fail(s, "The clock's second reading is impossible");
        else if (rtc_dt <= 0)
        {
            sec_fail(s, "The clock stands still");
            sec_note(s, "The clock chip or its quartz crystal needs a repair.");
        }
        else
        {
            int64_t diff = rtc_dt * 1000 - cpu_ms;
            if (diff < -1500 || diff > 1500)
                sec_warn(s, "The clock runs at the wrong speed (%lld s in %lld ms)", (long long)rtc_dt, (long long)cpu_ms);
            else
                sec_pass(s, "The clock runs (%lld s in %lld ms)", (long long)rtc_dt, (long long)cpu_ms);
        }
    }
    if (net_unix > 0 && va)
    {
        int64_t off = da.unix_time - net_unix;
        long long am = (long long)(off < 0 ? -off : off);
        if (am < 120)
            sec_pass(s, "Within %llds of internet time (UTC)", am);
        else
        {
            // The console's clock shows local time, so a difference that some
            // time zone has is no error: -12 to +14 hours in steps of 30
            // minutes, and the zones at +5:45, +8:45, +12:45 and +13:45.
            long long q = (am + 450) / 900, dist = am - q * 900; // from the nearest quarter of an hour
            dist = dist < 0 ? -dist : dist;
            bool range = q <= (off < 0 ? 48 : 56);
            bool zone = q % 2 == 0 || (off > 0 && (q == 23 || q == 35 || q == 51 || q == 55));
            if (range && zone && dist < 120)
                sec_info(s, "Differs from UTC by %lldh%02lld (time zone)", q / 4, q % 4 * 15);
            else
            {
                // The zone isn't known, so this is how far the clock is from the nearest one.
                long long least = !range ? am - (off < 0 ? 43200 : 50400) : zone ? dist : 900 - dist;
                long long days = (am + 43200) / 86400;
                if (least < 7200)
                    sec_info(s, "Clock is at least %lld min off (internet time)", least / 60);
                else if (days < 730)
                    sec_info(s, "Date is about %lld {1?day|days} off (internet time)", days);
                else
                    sec_info(s, "Date is about %lld years off (internet time)", (days + 182) / 365);
                sec_note(s, "Set the date and time in System Settings.");
            }
        }
    }
}
