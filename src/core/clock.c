// DS Medic - real-time clock checks.
// SPDX-License-Identifier: MIT
#include "clock.h"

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
        sec_fail(s, 60, "RTC chip does not respond");
        return;
    }
    dm_datetime da, db;
    bool va = dm_rtc_to_datetime(a, &da);
    if (!va)
    {
        sec_fail(s, 35, "RTC holds an invalid date/time");
        sec_note(s, "Raw: %02X %02X %02X %02X %02X %02X %02X", a->dt[0], a->dt[1], a->dt[2], a->dt[3], a->dt[4],
                 a->dt[5], a->dt[6]);
        sec_note(s, "Set the date in System Settings.");
    }
    else
    {
        sec_pass(s, "Date/time valid: %04d-%02d-%02d %02d:%02d:%02d", da.year, da.mon, da.day, da.hour, da.min, da.sec);
        if (dm_weekday_from_civil(da.year, da.mon, da.day) != da.wday)
            sec_info(s, "Stored weekday (%s) does not match the date", dm_weekday_name(da.wday));
        if (da.year == 2000 && da.mon == 1 && da.day == 1)
        {
            sec_warn(s, 10, "Clock is at its reset value (2000-01-01)");
            sec_note(s, "The clock lost power - set the date again.");
        }
        else if (build_year && da.year < build_year - 1)
            sec_warn(s, 3, "Clock year %d looks too early", da.year);
    }
    if (a->stat1 & 0x80)
        sec_warn(s, 10, "Power-loss flag set (POC): clock was reset");
    if (a->stat1 & 0x40)
        sec_warn(s, 15, "Low-voltage flag set (BLD): weak power supply");
    if (a->stat2 & 0x80)
        sec_warn(s, 5, "RTC test mode bit is set");
    sec_kv(s, ST_NONE, "Clock mode", "%s", (a->stat1 & 2) ? "24-hour" : "12-hour");

    if (b && b->ok && va)
    {
        bool vb = dm_rtc_to_datetime(b, &db);
        int64_t rtc_dt = vb ? db.unix_time - da.unix_time : 0;
        int64_t cpu_ms = (int64_t)((b->t_us - a->t_us) / 1000);
        if (!vb)
            sec_fail(s, 30, "Second reading of the RTC is invalid");
        else if (rtc_dt <= 0)
        {
            sec_fail(s, 40, "RTC is not counting (stopped clock)");
            sec_note(s, "The 32 kHz crystal may be damaged.");
        }
        else
        {
            int64_t diff = rtc_dt * 1000 - cpu_ms;
            if (diff < -1500 || diff > 1500)
                sec_warn(s, 10, "RTC ticks at the wrong rate (%llds in %lldms)", (long long)rtc_dt,
                         (long long)cpu_ms);
            else
                sec_pass(s, "RTC is ticking (%llds in %lld ms)", (long long)rtc_dt, (long long)cpu_ms);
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
            // The DS clock is local time; whole-hour offsets are time zones.
            long long rem = am % 1800;
            if (rem < 120 || rem > 1680)
                sec_info(s, "Differs from UTC by %lldh%02lld (time zone)", am / 3600, (am % 3600) / 60);
            else
                sec_info(s, "Clock is off by %lld min vs internet time", am / 60);
        }
    }
}
