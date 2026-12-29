// DS Medic - what the screens of the sound tests have in common.
// SPDX-License-Identifier: MIT
#include "sound_parts.h"
#include "lang.h"

static const page_button k_stop[] = { { K_B, "Stop", false } };

void sound_screen(const char *test, const char *step, const char *what, const char *hint)
{
    char text[200];
    phrase(text, sizeof(text), "%s\n\n%s", what, hint);
    top_describe(test, ICO_AUDIO, step, text, -1);
    bot_page();
    ui_card(SCR_BOT, 5, 5, SCR_W - 10, FOOT_Y - 9);
    buttons_draw(k_stop, 1);
    plat_snapshot(step);
}

bool sound_stopped(void)
{
    return buttons_input(k_stop, 1) || plat_quit_requested();
}

static void speaker_draw(int cx, const char *name, bool on, int frame)
{
    enum { CY = 64, R = 24 };
    ui_rect(SCR_BOT, cx - 46, CY - 46, 92, 110, C_PANEL);
    for (int i = 0; on && i < 3; i++) // waves that spread
    {
        const int r = R + (frame / 2 + i * 7) % 21;
        ui_circle(SCR_BOT, cx, CY, r, ui_mix(C_ACC, C_PANEL, (r - R) * 12));
    }
    ui_disc(SCR_BOT, cx, CY, R, on ? C_ACC : C_PANEL2);
    ui_icon(SCR_BOT, ICO_AUDIO, UI_BIG, cx - 12, CY - 12, on ? C_ON_ACC : C_DIMMER);
    ui_text_center(SCR_BOT, &font_bold, cx, CY + 48, on ? C_TEXT : C_DIM, name);
}

void speakers_draw(int pan, int frame)
{
    if (frame % 4)
        return;
    speaker_draw(66, "Left", pan >= 0 && pan < 96, frame);
    speaker_draw(SCR_W - 66, "Right", pan > 32, frame);
}
