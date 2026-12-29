// DS Medic - the hinge cable test. The cable of the upper screen runs through
// the hinge and breaks there first. Only the user can see it: DS Medic shows a
// picture while the lid moves, and asks.
// SPDX-License-Identifier: MIT
#include "lang.h"
#include "test_pictures.h"

static const char k_title[] = "Hinge Cable Test";

// Below the colour bars a gradient moves: flicker and lost colours show against it.
static void moving_gradient(int scr, int phase)
{
    for (int x = 0; x < SCR_W; x++)
    {
        const int v = (x * 2 + phase * 4) & 63;
        ui_vline(scr, x, 120, SCR_H - 120, gray15(v < 32 ? v : 63 - v));
    }
}

// False: B.
static bool show_bars(void)
{
    picture_bars(SCR_TOP);
    picture_bars(SCR_BOT);
    for (int f = 0; f < 60 * 60 && !plat_quit_requested(); f++) // a minute at most
    {
        if (f % 2 == 0)
        {
            moving_gradient(SCR_TOP, f / 2);
            moving_gradient(SCR_BOT, f / 2);
            ui_card(SCR_BOT, 30, 146, SCR_W - 60, 32);
            ui_text_inside(SCR_BOT, &font_bold, 30, 146, SCR_W - 60, 31, C_TEXT, "Move the lid, then press A");
        }
        if (f == 0)
            plat_snapshot(k_title);
        plat_frame();
        if (plat_in()->down & K_A)
            break;
        if (plat_in()->down & K_B)
            return false;
    }
    return true;
}

bool test_hinge(bool deep)
{
    (void)deep;
    if (!ask_yes_no(k_title,
                    "Both screens show colour bars. Slowly close the lid to about halfway and open it fully, a few "
                    "times, while you watch both screens.\n\nDo not close it all the way. Press A when done.",
                    "Start", "Cancel"))
        return false;
    if (!show_bars())
        return false;
    const int answer = ask_choice3(k_title,
                                   "While the lid moved, did either screen flicker, go white or black, show lines or "
                                   "lose colours?",
                                   "No, both stayed steady", "Yes, a screen flickered", "Not sure (no result)");
    if (answer < 0)
        return false;
    A.hinge = (dm_hinge){ .ran = true, .answer = answer };
    dm_section *s = sec_begin(SEC_HINGE);
    dm_hinge_report(&A.hinge, s);
    sec_end(s);
    return true;
}
