// DS Medic - the switch for everything that writes to the NAND, and what is
// checked before anything does.
//
// The NAND is the DSi's internal storage: with a wrong write the console may
// not start any more. So repairs of the NAND, and tools that change it, are
// hidden until they are turned on in Settings. Reading the NAND (the checks,
// a backup) needs no switch.
//
// nand_guard() stands before every write. It says nothing while all is well:
//   - the battery is at 70% or more, or the charger is connected;
//   - there is a backup of this console's NAND on the card, and it was checked.
// SPDX-License-Identifier: MIT
#include "repairmode.h"
#include "lang.h"

// The day this was true. The words change once somebody has tried it on a real DSi.
static const char k_untested[] = "Not tested\non real hardware\nas of December 23, 2026";

bool nand_here(void)
{
    return app_dsi() && !A.con.is_3ds && plat_bd_nand();
}

bool nand_tools_on(void)
{
    return A.set.nand_tools && nand_here();
}

static void warning_draw(void)
{
    const char *title = "Experimental NAND tools";
    ui_clear(SCR_TOP, C_BG);
    ui_round_rect(SCR_TOP, 4, 4, SCR_W - 8, SCR_H - 8, C_PANEL);
    ui_frame(SCR_TOP, 4, 4, SCR_W - 8, SCR_H - 8, C_WARN);
    ui_text_center(SCR_TOP, &font_bold, SCR_W / 2, 14, C_WARN, title);
    char big[3][64];
    int n = ui_wrap(k_untested, 25, big, 3);
    for (int i = 0; i < n; i++)
        ui_text_center(SCR_TOP, &font_big, SCR_W / 2, 38 + i * 24, C_WHITE, big[i]);
    draw_wrapped(SCR_TOP, 14, 118, 38, 6, C_TEXT,
             "These tools write to the NAND, the DSi's internal storage. So far they have only run on simulated consoles "
             "and in an emulator.");

    ui_clear(SCR_BOT, C_BG);
    bot_title(title, "");
    draw_wrapped(SCR_BOT, 8, 26, 40, 10, C_TEXT,
             "If something goes wrong, the DSi may not start any more. We recommend leaving these tools off.\n\nEach one "
             "still asks first. It also needs the battery at 70% or more (or the charger) and a NAND backup that DS Medic "
             "has checked.");
    plat_snapshot("nand switch");
}

void nand_tools_switch(void)
{
    if (!A.set.nand_tools)
    {
        warning_draw();
        if (!app_strong_yes("Turn on", "Leave off"))
            return;
    }
    A.set.nand_tools = !A.set.nand_tools;
    app_settings_save();
}

bool nand_power_ok(void)
{
    for (;;)
    {
        dm_battery b;
        dm_battery_decode(plat_battery_raw(), A.hw.dsi_mode, &b);
        if (dm_battery_ok_for_nand(&b))
            return true;
        char t[300];
        phrase(t, sizeof(t),
               "Before anything writes to the NAND, the battery has to be at %d%% or more, or the charger connected. It is "
               "at about %d%% now.\n\nConnect the charger, then choose Check again.",
               DM_NAND_POWER_PCT, b.percent_approx);
        if (!ask_yes_no("Battery too low", t, "Check again", "Cancel"))
            return false;
    }
}

bool nand_guard(void)
{
    return nand_power_ok() && nand_backup_need();
}
