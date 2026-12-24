// DS Medic - the Battery Test: how long a full battery lasts.
//
// No DS or DSi can measure how worn its battery is (src/core/console/power.c).
// What tells something is how long a full one lasts, next to the time that
// Nintendo gives for a new one. So the console runs until it turns itself off,
// and keeps a log on the card while it does. This reads the log.
// SPDX-License-Identifier: MIT
#ifndef DM_BATTERY_RUN_H
#define DM_BATTERY_RUN_H

#include "dm_common.h"
#include "report.h"

typedef enum
{
    DM_RUN_NONE = 0,  // no log
    DM_RUN_NOT_FULL,  // it did not start with a full battery
    DM_RUN_CHARGED,   // the charger was plugged in
    DM_RUN_TOO_SHORT, // it ended before the battery was low
    DM_RUN_STOPPED,   // stopped by the user (or the charger) after the low-battery warning
    DM_RUN_EMPTY,     // it ran until the console was off
} dm_run_state;

typedef struct
{
    dm_run_state state;
    uint32_t low_min; // minutes from full to the low-battery warning
    uint32_t end_min; // minutes from full to the end of the log
    // Nintendo's time for a new battery, in minutes; 0: this console is not in the table
    uint32_t new_from, new_to;
    bool any_level; // ... for all brightness levels: which one was on is not known
} dm_battery_run;

// The log is a text file:
//   # DSMedic battery log v1,<console>,<brightness>,<1 in DSi mode>
//   <seconds>,<level 0 to 15>,<1 with the charger>
//   # end                  only when the user stopped the test
int dm_run_head(char *out, size_t len, const char *console, int brightness, bool dsi_mode);
int dm_run_line(char *out, size_t len, uint32_t seconds, uint8_t raw, bool charging);
#define DM_RUN_END "# end\n"

void dm_run_read(const char *log, dm_battery_run *r);
// "6 to 9 hours"
void dm_run_new_hours(const dm_battery_run *r, char *out, size_t len);
void dm_run_report(const dm_battery_run *r, dm_section *s);

#endif // DM_BATTERY_RUN_H
