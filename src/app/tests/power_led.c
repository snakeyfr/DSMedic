// DS Medic - the power LED test.
//
// How the light is set: GBATEK, "DS Power Management Device" (register 0) and
// "DSi I2C Device 4Ah (BPTWL chip)" (register 63h).
// SPDX-License-Identifier: MIT
#include "app.h"
#include "lang.h"

// A DS or DS Lite can blink its power LED, and a DSi can choose the colour,
// but only in DSi mode. A 3DS can do neither.
bool power_led_can(void)
{
    return !A.con.dsi_family || (A.hw.dsi_mode && A.con.model == DM_MODEL_DSI);
}

void power_led_test(void)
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
    run_power();
    view_check(SEC_POWER);
}
