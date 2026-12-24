// DS Medic - the battery's gauge, the charger and the power chip.
// SPDX-License-Identifier: MIT
#ifndef DM_POWER_H
#define DM_POWER_H

#include "console.h"
#include "dm_common.h"
#include "report.h"

typedef struct
{
    uint8_t raw;   // what libnds' getBatteryLevel() gives
    uint8_t level; // the lower 4 bits of it
    bool charging; // the charger is connected
    bool ds_style; // the gauge only tells OK from low: DS, DS Lite, and a DSi in DS mode
    // The bars of the DSi's own battery icon, 0 to 4. With ds_style 4 is OK and
    // 1 is low. -1: not known, because a DSi's gauge moves to full while it charges.
    int bars;
} dm_battery;

void dm_battery_decode(uint8_t raw, bool dsi_mode, dm_battery *b);
// The gauge in words, such as "3 of 4 bars" or "low".
const char *dm_battery_words(const dm_battery *b);

// Before anything is written to the NAND: the charger is connected, or the
// battery has 70% or more. The gauge only has 4 bars, so that is 3 of them.
#define DM_NAND_BARS 3
bool dm_battery_ok_for_nand(const dm_battery *b);

void dm_power_check(const dm_battery *b, const dm_hwinfo *hw, const dm_console *c, dm_section *s);

#endif // DM_POWER_H
