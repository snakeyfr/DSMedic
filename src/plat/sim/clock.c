// DS Medic in the simulator - time. It is virtual: looking at the clock takes
// 25 us (--cpu-us) and a frame 16.715 ms, so every run gives the same result.
// Also the console's clock chip.
// SPDX-License-Identifier: MIT
#include "sim.h"
#include "clock.h"

#include <string.h>

uint64_t sim_us, sim_frame_us;

uint64_t dm_time_us(void)
{
    sim_us += (uint64_t)O.cpu_us;
    return sim_us;
}

// Simulated RTC: a base time set at a moment of virtual time.
static struct
{
    bool init;
    int64_t base_unix;
    uint64_t base_us;
    uint8_t stat1, stat2;
    bool garbage;
    uint8_t raw[7]; // returned as is while 'garbage'
} g_rtc;

static void rtc_init(void)
{
    if (g_rtc.init)
        return;
    g_rtc.init = true;
    g_rtc.stat1 = 0x02; // 24-hour mode
    g_rtc.base_unix = dm_unix_from_civil(2026, 12, 20, 10, 0, 0);
    if (O.rtc_reset)
    {
        g_rtc.base_unix = dm_unix_from_civil(2000, 1, 1, 0, 0, 0);
        g_rtc.stat1 = 0x00; // after the chip reset: 12-hour mode
    }
    if (O.rtc_invalid)
    {
        static const uint8_t junk[7] = { 0x9A, 0x13, 0x45, 0x07, 0x2B, 0x7A, 0x66 };
        g_rtc.garbage = true;
        memcpy(g_rtc.raw, junk, 7);
    }
}

void rtc_fill(dm_arm7_info *o)
{
    rtc_init();
    // base + virtual seconds (frozen if --rtc-stopped)
    uint64_t el = sim_us - g_rtc.base_us;
    if (O.rtc_ppm)
        el = (uint64_t)((double)el * (1.0 + (double)O.rtc_ppm / 1e6));
    uint64_t secs = O.rtc_stopped ? 0 : el / 1000000;
    int64_t t = g_rtc.base_unix + (int64_t)secs;
    int64_t days = t / 86400, rem = t % 86400;
    // civil from days (H. Hinnant)
    int64_t z = days + 719468, era = z / 146097, doe = z - era * 146097;
    int64_t yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
    int64_t y = yoe + era * 400, doy = doe - (365 * yoe + yoe / 4 - yoe / 100), mp = (5 * doy + 2) / 153;
    int d = (int)(doy - (153 * mp + 2) / 5 + 1), m = (int)(mp < 10 ? mp + 3 : mp - 9);
    if (m <= 2)
        y++;
    int hh = (int)(rem / 3600), mm = (int)(rem / 60 % 60), ss = (int)(rem % 60);
#define BCD(v) ((uint8_t)((((v) / 10) << 4) | ((v) % 10)))
    o->rtc_ok = 1;
    o->rtc_stat1 = g_rtc.stat1;
    o->rtc_stat2 = g_rtc.stat2;
    o->rtc_dt[0] = BCD((int)(y % 100));
    o->rtc_dt[1] = BCD(m);
    o->rtc_dt[2] = BCD(d);
    o->rtc_dt[3] = (uint8_t)dm_weekday_from_civil((int)y, m, d);
    if (g_rtc.stat1 & 0x02)
        o->rtc_dt[4] = (uint8_t)(BCD(hh) | (hh >= 12 ? 0x40 : 0));
    else
        o->rtc_dt[4] = (uint8_t)(BCD(hh % 12) | (hh >= 12 ? 0x40 : 0));
    o->rtc_dt[5] = BCD(mm);
    o->rtc_dt[6] = BCD(ss);
    if (g_rtc.garbage)
        memcpy(o->rtc_dt, g_rtc.raw, 7);
#undef BCD
}

bool plat_rtc_write(const uint8_t d[9], bool reset_first, dm_arm7_info *out)
{
    rtc_init();
    if (!O.rtc_write_fail)
    {
        if (reset_first)
        {
            g_rtc.garbage = false;
            g_rtc.base_unix = dm_unix_from_civil(2000, 1, 1, 0, 0, 0);
            g_rtc.base_us = sim_us;
            g_rtc.stat1 = 0;
        }
        g_rtc.stat1 = d[0] & 0x0E;
        g_rtc.stat2 = d[1];
        const uint8_t *t = d + 2;
        bool ok = true;
        for (int i = 0; i < 7; i++)
            ok = ok && dm_bcd_valid(t[i] & (i == 4 ? 0x3F : 0xFF));
        int yy = (int)dm_bcd2bin(t[0]), mo = (int)dm_bcd2bin(t[1]), dd = (int)dm_bcd2bin(t[2]);
        int hh = (int)dm_bcd2bin(t[4] & 0x3F), mi = (int)dm_bcd2bin(t[5]), ss = (int)dm_bcd2bin(t[6]);
        if (!(g_rtc.stat1 & 0x02))
            hh = hh % 12 + ((t[4] & 0x40) ? 12 : 0);
        ok = ok && mo >= 1 && mo <= 12 && dd >= 1 && dd <= 31 && hh < 24 && mi < 60 && ss < 60;
        if (ok)
        {
            g_rtc.garbage = false;
            g_rtc.base_unix = dm_unix_from_civil(2000 + yy, mo, dd, hh, mi, ss);
            g_rtc.base_us = sim_us;
        }
        else
        {
            g_rtc.garbage = true; // the chip keeps what it was given
            memcpy(g_rtc.raw, t, 7);
        }
    }
    if (out)
        plat_arm7(DM_CMD_RTC, 0, out);
    return true;
}

int64_t plat_unix_time(void)
{
    rtc_init();
    if (g_rtc.garbage)
        return 0;
    return g_rtc.base_unix + (int64_t)((sim_us - g_rtc.base_us) / 1000000);
}
