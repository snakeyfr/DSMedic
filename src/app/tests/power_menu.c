// DS Medic - the Battery & Power menu, and the power LED test.
// SPDX-License-Identifier: MIT
#include "app.h"
#include "lang.h"

// A DS or DS Lite can blink its power LED, and a DSi can choose the colour,
// but only in DSi mode. A 3DS can do neither.
static bool led_can(void)
{
    return !A.con.dsi_family || (A.hw.dsi_mode && A.con.model == DM_MODEL_DSI);
}

static void led_test(void)
{
    const bool dsi = A.con.dsi_family;
    if (!ask_yes_no("Power LED test",
                    dsi ? "The power LED will turn red, then blue, and then go back to normal. Watch the LED."
                        : "The power LED will blink fast, then slowly, then light steadily again. Watch the LED.",
                    "Start", "Cancel"))
        return;
    top_header();
    top_identity(58);
    ui_text_center(SCR_TOP, &font_bold, SCR_W / 2, 110, C_ACC_L, "Watch the power LED");
    const struct
    {
        int mode;
        const char *what;
    } steps[3] = { { dsi ? 1 : 2, dsi ? "Red..." : "Blinking fast..." },
                   { dsi ? 2 : 1, dsi ? "Blue..." : "Blinking slowly..." },
                   { 0, dsi ? "Back to normal" : "Steady on" } };
    for (int i = 0; i < 3; i++)
    {
        ui_clear(SCR_BOT, C_BG);
        bot_title("Power LED test", "");
        ui_text_center(SCR_BOT, &font_bold, SCR_W / 2, 90, C_TEXT, steps[i].what);
        plat_snapshot("led");
        plat_led(steps[i].mode);
        for (int f = 0; f < 180; f++)
            plat_frame();
    }
    A.led_result = ask_yes_no("Power LED test",
                              dsi ? "Did the LED turn red, then blue, and then go back to normal?"
                                  : "Did the LED blink fast, then slowly, then stay on?",
                              "Yes", "No")
                       ? 1
                       : 2;
}

// ---------------------------------------------------------------------------
// menu

static void rerun_power(int idx)
{
    (void)idx;
    run_power();
}

void power_menu(void)
{
    static int sel = 0;
    for (;;)
    {
        char res[96];
        if (A.bh.have_result)
            phrase(res, sizeof(res), "Last result: %lu h %02lu min, health about %d%%.",
                   (unsigned long)(A.bh.runtime_min / 60), (unsigned long)(A.bh.runtime_min % 60), A.bh.health_pct);
        else
            phrase(res, sizeof(res), "No completed runtime test yet.");
        char desc[200];
        phrase(desc, sizeof(desc),
               "Runs the battery from full until the console turns off (several hours) and compares the "
               "runtime with a new battery. %s",
               res);
        menu_item items[] = {
            { "Check battery & power", "Battery level, charger, power management chip and temperature.", SEC_POWER,
              false, NULL },
            { "Battery runtime test", desc, -1, false, NULL },
            { "Battery Health Test", "The guided check with a verdict, as on the start screen.", -1, false,
              NULL },
            { "Power LED test",
              A.con.dsi_family ? "Shows the power LED's colours so you can check that it works."
                               : "Blinks the power LED so you can check that it works.",
              -1, false, NULL },
        };
        int c = menu_pick("Battery & Power", items, (int)DM_ARRAY_LEN(items) - !led_can(), &sel, NULL);
        if (c < 0)
            return;
        if (c == 0)
        {
            run_power();
            view_section(&A.sec[SEC_POWER], rerun_power);
        }
        else if (c == 1)
        {
            battery_runtime_test();
            run_power();
            view_section(&A.sec[SEC_POWER], rerun_power);
        }
        else if (c == 2)
            battery_health_test();
        else
        {
            led_test();
            run_power();
            view_section(&A.sec[SEC_POWER], rerun_power);
        }
    }
}
