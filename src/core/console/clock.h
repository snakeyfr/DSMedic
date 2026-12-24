// DS Medic - the clock chip: date and time, and whether it runs.
// SPDX-License-Identifier: MIT
#ifndef DM_CLOCK_H
#define DM_CLOCK_H

#include "dm_common.h"
#include "report.h"

typedef struct
{
    bool ok;
    uint8_t stat1, stat2;
    uint8_t dt[7];
    uint64_t t_us; // dm_time_us() when sampled
} dm_rtc_sample;

typedef struct
{
    bool valid;
    int year, mon, day, wday, hour, min, sec;
    int64_t unix_time;
} dm_datetime;

bool dm_rtc_to_datetime(const dm_rtc_sample *s, dm_datetime *d);
int64_t dm_unix_from_civil(int y, int m, int d, int hh, int mm, int ss);
int dm_weekday_from_civil(int y, int m, int d); // 0 = Sunday
// Inverse of dm_unix_from_civil.
void dm_civil_from_unix(int64_t t, int *y, int *m, int *d, int *hh, int *mm, int *ss);
int dm_days_in_month(int y, int m);
// Date and time in the RTC's format for 24-hour mode (BCD, weekday 0 =
// Sunday). Years 2000..2099. Returns false for an impossible date.
bool dm_rtc_encode(int y, int mo, int d, int hh, int mi, int ss, uint8_t dt[7]);

// a and b sampled >= 2 s apart. net_unix: internet time if known (0 = none)
void dm_rtc_check(const dm_rtc_sample *a, const dm_rtc_sample *b, int64_t net_unix, int build_year, dm_section *s);

#endif // DM_CLOCK_H
