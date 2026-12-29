// DS Medic - clock accuracy: times the clock chip against the processor's
// clock. What the result means is in src/core/tests/extratests.c.
// SPDX-License-Identifier: MIT
#include "app.h"
#include "lang.h"

#include <string.h>

static const char k_title[] = "Clock Accuracy";

typedef struct
{
    uint64_t at;      // when the clock's seconds changed: the middle of the two readings around it
    uint32_t within;  // how far apart those two were
    int64_t unix_time; // what the clock said afterwards
} clock_edge;

typedef enum
{
    EDGE_FOUND,
    EDGE_STOPPED, // the clock does not tick
    EDGE_NO_DATE, // it cannot be read, or has an impossible date
} edge_result;

static edge_result find_edge(clock_edge *e)
{
    dm_rtc_sample a, b;
    dm_datetime d;
    if (!app_rtc_time(&a) || !a.ok || !dm_rtc_to_datetime(&a, &d))
        return EDGE_NO_DATE;
    uint64_t last = a.t_us;
    while (last - a.t_us < 1600000)
    {
        if (!app_rtc_time(&b) || !b.ok)
            return EDGE_NO_DATE;
        if (memcmp(a.dt, b.dt, sizeof(a.dt)))
        {
            if (!dm_rtc_to_datetime(&b, &d))
                return EDGE_NO_DATE;
            *e = (clock_edge){ last + (b.t_us - last) / 2, (uint32_t)(b.t_us - last), d.unix_time };
            return EDGE_FOUND;
        }
        last = b.t_us;
    }
    return EDGE_STOPPED;
}

// Waits until shortly before the edge to stop at, 0.3 to 1.3 seconds before the end. False: B.
static bool wait_long(uint64_t since, uint64_t want)
{
    for (;;)
    {
        const uint64_t over = dm_time_us() - since;
        if (over + 700000 >= want)
            return true;
        char b[48];
        phrase(b, sizeof(b), "Timing the clock: %lu s left", (unsigned long)((want - over) / 1000000));
        if (!work_tick((int)(over * 100 / want), b))
            return false;
    }
}

bool test_drift(bool deep)
{
    (void)deep;
    const int c = ask_choice3(k_title,
                              "Times the clock chip against the processor's clock, to find out how many seconds a day "
                              "it gains or loses.\n\nB stops.",
                              "1 minute", "5 minutes (more exact)", "Cancel");
    if (c < 0)
        return false;
    clock_edge from = { 0 }, to = { 0 };
    work_begin(k_title, "Waiting for the clock's next second...");
    edge_result r = find_edge(&from);
    const bool stopped = r == EDGE_FOUND && !wait_long(from.at, (c == 0 ? 60u : 300u) * 1000000ull);
    if (r == EDGE_FOUND && !stopped)
        r = find_edge(&to);
    work_end();
    if (stopped)
        return false;
    if (r == EDGE_NO_DATE)
    {
        msg_box(k_title, "The clock could not be read, or holds an impossible date. Run the Clock (RTC) check, and set "
                         "the clock in Repair Mode first.");
        return false;
    }
    if (r == EDGE_STOPPED)
        app_error("clock accuracy: the clock did not tick");
    A.clockacc = (dm_clockacc){ .ran = true,
                                .stopped = r == EDGE_STOPPED,
                                .rtc_s = to.unix_time - from.unix_time,
                                .elapsed_us = to.at - from.at,
                                .edge_us = DM_MAX(from.within, to.within) };
    dm_section *s = sec_begin(SEC_DRIFT);
    dm_clockacc_report(&A.clockacc, s);
    sec_end(s);
    return true;
}
