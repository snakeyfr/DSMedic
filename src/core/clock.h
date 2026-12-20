// DS Medic - real-time clock checks.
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

// a and b sampled >= 2 s apart. net_unix: internet time if known (0 = none)
void dm_rtc_check(const dm_rtc_sample *a, const dm_rtc_sample *b, int64_t net_unix, int build_year, dm_section *s);

#endif // DM_CLOCK_H
