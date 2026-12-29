// DS Medic - More > Settings.
// SPDX-License-Identifier: MIT
#include "app.h"
#include "lang.h"

enum
{
    HEAD_LOOK,
    THEME,
    LANGUAGE,
    HEAD_PRIVACY,
    PRIVACY,
    DIAGNOSTICS,
    HEAD_NEW,
    UNLOCK,
    TESTER,
    HEAD_CHECKS,
    THOROUGH,
    EXPERIMENTAL,
    ROWS
};

static int on_off(bool on)
{
    return on ? LIST_ON : LIST_OFF;
}

const char *thorough_about(void)
{
    return app_dsi() ? "ON: the NAND and card checks also walk through every folder, follow every file and verify every "
                       "installed title. That takes longer. The Full Report asks each time."
                     : "ON: the card check also walks through every folder and follows every file. That takes longer. The "
                       "Full Report asks each time.";
}

static const char *on_off_word(int consent)
{
    return consent == DM_CONSENT_IN ? "ON" : "OFF";
}

static int choose(int *sel)
{
    static char theme[40], language[40];
    theme_label(theme, sizeof(theme));
    lang_label(language, sizeof(language));
    const menu_item items[ROWS] = {
        [HEAD_LOOK] = { .label = "Look", .head = true, .sec = -1 },
        [THEME] = { .label = "Colours", .value = theme, .icon = ICO_PALETTE, .sec = -1,
                    .desc = "Pick the colours of DS Medic. Console colour follows the favourite colour chosen in the "
                            "console's own settings. The choice is kept on the card." },
        [LANGUAGE] = { .label = "Language", .value = language, .icon = ICO_LANGUAGE, .sec = -1,
                       .desc = "DS Medic speaks the console's language: English, French, German, Italian or Spanish. Or "
                               "pick one here. Reports and logs stay in English, so that anybody can help with them." },
        [HEAD_PRIVACY] = { .label = "Privacy", .head = true, .sec = -1 },
        [PRIVACY] = { .label = "Privacy mode", .icon = ICO_EYE, .sec = -1, .toggle = on_off(A.privacy),
                      .desc = "ON: serial numbers, MAC address, IP address, network names and the user name are masked in "
                              "reports (recommended when posting a report online)." },
        [DIAGNOSTICS] = { .label = "Diagnostics", .value = on_off_word(A.set.diag_consent), .icon = ICO_SEND, .sec = -1,
                          .desc = "Reports that help improve DS Medic: turn them on or off, see what they hold and where "
                                  "they go, or delete what this console sent." },
        [HEAD_NEW] = { .label = "New things first", .head = true, .sec = -1 },
        [UNLOCK] = { .label = "Unlocked features", .value = on_off_word(A.set.unlock), .icon = ICO_LOCK, .sec = -1,
                     .desc = "New features before everybody gets them, when the DS Medic server has unlocked them for "
                             "this console. Turn them off here, or see the number they go by." },
        [TESTER] = { .label = "Ask to be a tester", .value = tester_state(), .icon = ICO_FLASK, .sec = -1,
                     .desc = "Testers get new tools and versions before everybody else, and say how they do. You type a "
                             "name and a few words, and the answer comes as a message." },
        [HEAD_CHECKS] = { .label = "Checks and repairs", .head = true, .sec = -1 },
        [THOROUGH] = { .label = "Thorough checks", .icon = ICO_TARGET, .sec = -1, .toggle = on_off(A.set.thorough),
                       .desc = thorough_about() },
        [EXPERIMENTAL] = { .label = "Experimental tools", .icon = ICO_WARNING, .sec = -1,
                           .toggle = on_off(A.set.experimental),
                           .desc = "Repairs and tools that write straight to the NAND, the card's file system or the "
                                   "firmware chip. Nobody has tried them on a real console yet, so they are hidden while "
                                   "this is off. The checks only read." },
    };
    return menu_pick("Settings", items, ROWS, sel, NULL);
}

void settings_menu(void)
{
    static int sel;
    for (;;)
        switch (choose(&sel))
        {
            case THEME:
                theme_menu();
                break;
            case LANGUAGE:
                lang_menu();
                break;
            case PRIVACY:
                app_privacy(!A.privacy);
                break;
            case DIAGNOSTICS:
                diag_settings_menu();
                break;
            case UNLOCK:
                unlock_menu();
                break;
            case TESTER:
                tester_ask();
                break;
            case THOROUGH:
                A.set.thorough = !A.set.thorough;
                app_settings_save();
                break;
            case EXPERIMENTAL:
                experimental_switch();
                break;
            default:
                return;
        }
}
