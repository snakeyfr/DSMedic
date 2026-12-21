// DS Medic - the guided Battery Health Test: the charge at rest, under load
// and after a rest (a worn battery's voltage drops under load and comes back
// at rest), whether the console sees the charger, and a health verdict that
// also uses the runtime test's measured capacity when there is one.
// SPDX-License-Identifier: MIT
#ifndef DM_BATTEST_H
#define DM_BATTEST_H

#include "dm_common.h"
#include "power.h"
#include "report.h"

typedef enum
{
    DM_CHG_NOT_TESTED = 0,
    DM_CHG_SEEN,     // charging was reported after the charger was plugged in
    DM_CHG_NOT_SEEN, // the user says it is plugged in, the console does not see it
    DM_CHG_SKIPPED,
} dm_chg_result;

typedef struct
{
    bool ran;
    bool ds_style;         // only high/low (DS mode): 4 bars = high, 1 = low
    bool on_charger;       // the charger stayed in during the load test
    int rest_bars;         // 0..4 at rest, -1 unknown
    int load_bars;         // lowest under load
    int after_bars;        // after a rest
    uint32_t load_s;       // seconds under load
    dm_chg_result charger;
} dm_battest;

typedef enum
{
    DM_BV_UNKNOWN = 0,
    DM_BV_GOOD,
    DM_BV_FAIR,
    DM_BV_WORN,
    DM_BV_REPLACE,
} dm_bverdict;

const char *dm_bverdict_name(dm_bverdict v); // "Good", "Fair", "Worn", "Replace soon", "Unknown"
// Bars lost under load that came back after the rest (0 when none or unknown).
int dm_battest_sag(const dm_battest *t);
// The battery's health from the load test and the runtime test (either may be missing).
dm_bverdict dm_battery_verdict(const dm_battest *t, const dm_batt_health *h);
void dm_battest_report(const dm_battest *t, const dm_batt_health *h, dm_section *s);

#endif // DM_BATTEST_H
