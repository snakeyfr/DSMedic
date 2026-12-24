// DS Medic - the switch for the experimental tools, and what is checked
// before anything writes to the NAND.
//
// Experimental are the repairs that write straight to the NAND (the DSi's
// internal storage), to the card's file system or to the chip with the
// settings, and the tools that change the NAND. A wrong write can keep a
// console from starting or lose files, and nobody has tried these on a real
// console yet. So they stay hidden until they are turned on in Settings; until
// then Repair Mode says how a PC or the console's own menu mends the same
// thing. The checks and a NAND backup only read and need no switch.
//
// nand_guard() stands before every write to the NAND. It says nothing while
// all is well:
//   - the battery is at 70% or more, or the charger is connected;
//   - there is a backup of this console's NAND on the card, and it was checked.
// SPDX-License-Identifier: MIT
#include "repairmode.h"
#include "lang.h"

// The day this was true. The words change once somebody has tried it on a real console.
static const char k_untested[] = "Not tested\non real hardware\nas of December 23, 2026";

bool nand_here(void)
{
    return app_dsi() && !A.con.is_3ds && plat_bd_nand();
}

bool experimental_on(void)
{
    return A.set.experimental;
}

bool nand_tools_on(void)
{
    return experimental_on() && nand_here();
}

static void warning_draw(void)
{
    const char *title = "Experimental tools";
    ui_clear(SCR_TOP, C_BG);
    ui_round_rect(SCR_TOP, 4, 4, SCR_W - 8, SCR_H - 8, C_PANEL);
    ui_frame(SCR_TOP, 4, 4, SCR_W - 8, SCR_H - 8, C_WARN);
    ui_text_center(SCR_TOP, &font_bold, SCR_W / 2, 14, C_WARN, title);
    char big[3][64];
    int n = ui_wrap(k_untested, 25, big, 3);
    for (int i = 0; i < n; i++)
        ui_text_center(SCR_TOP, &font_big, SCR_W / 2, 38 + i * 24, C_WHITE, big[i]);
    draw_wrapped(SCR_TOP, 14, 118, 38, 6, C_TEXT,
                 nand_here() ? "These tools write straight to the NAND, the DSi's internal storage, or to the card's file "
                               "system. So far they have only run on simulated consoles and in an emulator."
                             : "These repairs write straight to the card's file system or to the chip with the console's "
                               "settings. So far they have only run on simulated consoles and in an emulator.");

    ui_clear(SCR_BOT, C_BG);
    bot_title(title, "");
    draw_wrapped(SCR_BOT, 8, 26, 40, 10, C_TEXT,
                 nand_here() ? "If something goes wrong, the DSi may not start any more, or files on the card are lost. We "
                               "recommend leaving these tools off.\n\nEach one still asks first. To write to the NAND, it "
                               "also needs the battery at 70% or more (or the charger) and a NAND backup that DS Medic has "
                               "checked."
                             : "If something goes wrong, files on the card can be lost. We recommend leaving these repairs "
                               "off: a PC can check and repair the card, and the console writes its settings anew when you "
                               "save them in its own menu.\n\nEach repair still asks first.");
    plat_snapshot("experimental");
}

void experimental_switch(void)
{
    if (!A.set.experimental)
    {
        warning_draw();
        if (!app_strong_yes("Turn on", "Leave off"))
            return;
    }
    A.set.experimental = !A.set.experimental;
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
               "Before anything writes to the NAND, the battery has to be at 70%% or more (3 of its 4 bars), or the "
               "charger connected.\n\nThe battery now: %s. Connect the charger, then choose Check again.",
               dm_battery_words(&b));
        if (!ask_yes_no("Battery too low", t, "Check again", "Cancel"))
            return false;
    }
}

bool nand_guard(void)
{
    return nand_power_ok() && nand_backup_need();
}
