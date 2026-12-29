// DS Medic - the Chip Test: whether the chips on the board answer, and whether
// the units inside the main chip give the right answers. The questions are in
// core/tests/chiptest.h.
// SPDX-License-Identifier: MIT
#include "app.h"
#include "lang.h"

#include <string.h>

bool chips_ask(dm_chip_results *r)
{
    static const char *const k_doing[DM_UNITS] = {
        [DM_UNIT_LINK] = "Asking the second processor...",
        [DM_UNIT_DIVIDER] = "Dividing...",
        [DM_UNIT_ROOTS] = "Taking square roots...",
        [DM_UNIT_DMA] = "Copying...",
        [DM_UNIT_TIMERS] = "Timing the timers...",
        [DM_UNIT_INTERRUPTS] = "Counting interrupts...",
        [DM_UNIT_MATRICES] = "3D sums...",
        [DM_UNIT_3D] = "Drawing a 3D picture...",
        [DM_UNIT_2D] = "Reading the picture back...",
    };
    memset(r, 0, sizeof(*r));
    for (int i = 0; i < DM_UNITS; i++)
    {
        if (!work_tick(i * 100 / (DM_UNITS + 1), k_doing[i]))
            return false;
        r->unit[i] = plat_chip_ask((dm_unit)i);
    }
    if (!work_tick(DM_UNITS * 100 / (DM_UNITS + 1), "Counting pictures per second..."))
        return false;
    r->frame_ns = plat_frame_ns();
    return true;
}

bool run_chips(bool deep)
{
    (void)deep;
    dm_section *s = sec_begin(SEC_CHIPS);
    dm_chip_results r;
    work_begin("Chip Test", "Asking the second processor...");
    const bool done = chips_ask(&r);
    work_end();
    if (done)
    {
        dm_board_report(&A.hw, s);
        dm_chip_report(&r, s);
    }
    else
        sec_skip(s, "Cancelled");
    sec_end(s);
    return done;
}
