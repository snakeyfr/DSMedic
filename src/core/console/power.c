// DS Medic - the battery's gauge, the charger and the power chip.
//
// There is no voltage or capacity to read on any of these consoles:
//   DS, DS Lite  one bit, "battery low" (GBATEK, "DS Power Management Device")
//   DSi          a level from 0 to F, of which the menu shows 4 bars (GBATEK,
//                "DSi I2C Device 4Ah (BPTWL chip)")
// libnds makes one number of both: https://github.com/blocksds/libnds,
// source/arm7/system.c, getBatteryLevel(). A DSi in DS mode is like a DS.
// SPDX-License-Identifier: MIT
#include "power.h"

#include "lang.h"

void dm_battery_decode(uint8_t raw, bool dsi_mode, dm_battery *b)
{
    memset(b, 0, sizeof(*b));
    b->raw = raw;
    b->level = raw & 0x0F;
    b->charging = (raw & 0x80) != 0;
    b->ds_style = !dsi_mode;
    if (b->ds_style)
        b->bars = b->level >= 8 ? 4 : 1;
    else if (b->charging)
        b->bars = -1;
    else // F: 4 bars, B: 3, 7: 2, 3: one red bar, 1: it blinks, 0: empty
        b->bars = (b->level + 1) / 4;
}

const char *dm_battery_words(const dm_battery *b)
{
    static const char *const k_words[5] = { "nearly empty", "1 of 4 bars", "2 of 4 bars", "3 of 4 bars", "4 of 4 bars" };
    if (b->ds_style)
        return b->bars >= 4 ? N_("OK") : N_("low");
    return b->bars < 0 ? "not known while charging" : k_words[b->bars];
}

bool dm_battery_ok_for_nand(const dm_battery *b)
{
    return b->charging || b->bars >= DM_NAND_BARS;
}

void dm_power_check(const dm_battery *b, const dm_hwinfo *hw, const dm_console *c, dm_section *s)
{
    if (b->bars < 0)
        sec_info(s, "Battery: not known while the charger is connected");
    else if (b->bars <= 1)
    {
        sec_warn(s, "Battery: %s", dm_battery_words(b));
        // https://en-americas-support.nintendo.com/app/answers/detail/a_id/4045 (DS) and 3833 (DSi)
        sec_note(s, "The power light turns red at around 30%%, says Nintendo. Charge the console.");
    }
    else
        sec_pass(s, "Battery: %s", dm_battery_words(b));
    sec_kv(s, ST_NONE, "Charger", "%s", b->charging ? "connected" : "not connected");
    if (b->ds_style)
        sec_note(s, "%s", c->dsi_family ? "In DS mode, a DSi only tells OK from low."
                                        : "A DS or DS Lite only tells OK from low.");

    if (hw->arm7_ok && hw->a7.pm_ok && !c->dsi_family && !(hw->a7.pm[0] & 0x0C))
        sec_warn(s, "The power chip says that both backlights are off");
    if (c->has_bptwl && hw->a7.bptwl_ok)
        sec_kv(s, ST_NONE, "BPTWL battery", "%02X", hw->a7.bptwl[6]);
}
