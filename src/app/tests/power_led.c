// DS Medic - the power LED test.
//
// How the light is set: GBATEK, "DS Power Management Device" (register 0) and
// "DSi I2C Device 4Ah (BPTWL chip)" (register 63h).
// SPDX-License-Identifier: MIT
#include "app.h"
#include "lang.h"

static const char k_title[] = "Power LED test";

#define STEP_FRAMES 180

// A DS or DS Lite can blink its power LED, and a DSi can choose the colour,
// but only in DSi mode. A 3DS can do neither.
bool power_led_can(void)
{
    return !A.con.dsi_family || (A.hw.dsi_mode && A.con.model == DM_MODEL_DSI);
}

typedef struct
{
    int mode; // of plat_led()
    const char *what;
    uint16_t color;
    int blink; // frames that it is on, and then off. 0: it is steady
} light_step;

#define RED RGB15C(0xF0, 0x30, 0x28)
#define BLUE RGB15C(0x40, 0x90, 0xFF)
#define GREEN RGB15C(0x48, 0xD8, 0x60)
static const light_step k_dsi[] = { { 1, "Red...", RED, 0 }, { 2, "Blue...", BLUE, 0 }, { 0, "Back to normal", BLUE, 0 } };
static const light_step k_ds[] = { { 2, "Blinking fast...", GREEN, 8 },
                                   { 1, "Blinking slowly...", GREEN, 30 },
                                   { 0, "Steady on", GREEN, 0 } };

// The drawn console shows what the light on the real one should do.
static void step_show(const light_step *st)
{
    art_look a = { .part = { [ART_LIGHT] = st->color } };
    top_page(k_title);
    ui_text_center(SCR_TOP, &font_big, SCR_W / 2, 24, C_TEXT, "Watch the power LED");
    bot_page();
    ui_card(SCR_BOT, 40, 50, SCR_W - 80, 84);
    ui_text_inside(SCR_BOT, &font_big, 40, 104, SCR_W - 80, 24, C_TEXT, st->what);
    plat_led(st->mode);
    for (int f = 0; f < STEP_FRAMES; f++)
    {
        if (f == 0 || (st->blink && f % st->blink == 0))
        {
            const bool on = !st->blink || f / st->blink % 2 == 0;
            a.part[ART_LIGHT] = on ? st->color : RGB15C(0x40, 0x48, 0x48);
            art_console(SCR_TOP, 70, 54, 116, &a, NULL, NULL);
            ui_disc(SCR_BOT, SCR_W / 2, 78, 15, a.part[ART_LIGHT]);
        }
        if (f == 0)
            plat_snapshot("led");
        plat_frame();
    }
}

void power_led_test(void)
{
    const bool dsi = A.con.dsi_family;
    if (!ask_yes_no(k_title,
                    dsi ? "The power LED will turn red, then blue, and then go back to normal. Watch the LED."
                        : "The power LED will blink fast, then slowly, then light steadily again. Watch the LED.",
                    "Start", "Cancel"))
        return;
    for (int i = 0; i < 3; i++)
        step_show(dsi ? &k_dsi[i] : &k_ds[i]);
    const bool right = ask_yes_no(k_title,
                                  dsi ? "Did the LED turn red, then blue, and then go back to normal?"
                                      : "Did the LED blink fast, then slowly, then stay on?",
                                  "Yes", "No");
    A.led_result = right ? 1 : 2;
    run_power(false);
    view_check(SEC_POWER);
}
