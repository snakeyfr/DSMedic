// DS Medic - More > Settings.
// SPDX-License-Identifier: MIT
#include "app.h"
#include "lang.h"

void settings_menu(void)
{
    static int sel = 0;
    for (;;)
    {
        enum
        {
            S_PRIVACY,
            S_THOROUGH,
            S_DIAG,
            S_UNLOCK,
            S_THEME,
            S_LANG,
            S_VIEW,
            S_NAND, // last: only where the NAND can be reached
            S_COUNT
        };
        char l[S_COUNT][64], tl[40], ll[40];
        phrase(l[S_PRIVACY], sizeof(l[0]), "Privacy mode: %s", A.privacy ? "ON" : "OFF");
        phrase(l[S_THOROUGH], sizeof(l[0]), "Thorough checks: %s", A.thorough ? "ON" : "OFF");
        phrase(l[S_DIAG], sizeof(l[0]), "Diagnostics (%s)", A.set.diag_consent == DM_CONSENT_IN ? "ON" : "OFF");
        phrase(l[S_UNLOCK], sizeof(l[0]), "Unlocked features (%s)", A.set.unlock == DM_CONSENT_IN ? "ON" : "OFF");
        theme_label(tl, sizeof(tl));
        phrase(l[S_THEME], sizeof(l[0]), "Colours: %s", tl);
        lang_label(ll, sizeof(ll));
        phrase(l[S_LANG], sizeof(l[0]), "Language: %s", ll);
        phrase(l[S_VIEW], sizeof(l[0]), "Results: %s", A.set.plain ? "In plain words" : "With scores");
        phrase(l[S_NAND], sizeof(l[0]), "Experimental NAND tools: %s", A.set.nand_tools ? "ON" : "OFF");
        const menu_item items[S_COUNT] = {
            [S_PRIVACY] = { l[S_PRIVACY],
              "ON: serial numbers, MAC address, IP address, network names and the user name are masked in reports "
              "(recommended when posting a report online).",
              -1, false, NULL },
            [S_THOROUGH] = { l[S_THOROUGH],
              "ON: the NAND and card checks also walk through every folder, follow every file and verify every "
              "installed title. That takes longer. The Full Report asks each time.",
              -1, false, NULL },
            [S_DIAG] = { l[S_DIAG],
              "Reports that help improve DS Medic: turn them on or off, see what they hold and where they go, or "
              "delete what this console sent.",
              -1, false, NULL },
            [S_UNLOCK] = { l[S_UNLOCK],
              "New features before everybody gets them, when the DS Medic server has unlocked them for this console. "
              "Turn them off here, or see the number they go by.",
              -1, false, NULL },
            [S_THEME] = { l[S_THEME],
              "Pick the colours of DS Medic. Console colour follows the favourite colour chosen in the console's own "
              "settings. The choice is kept on the card.",
              -1, false, NULL },
            [S_LANG] = { l[S_LANG],
              "DS Medic speaks the console's language: English, French, German, Italian or Spanish. Or pick one here. "
              "Reports and logs stay in English, so that anybody can help with them.",
              -1, false, NULL },
            [S_VIEW] = { l[S_VIEW],
              "In plain words: after the checks, one word for each part of the console (Good, Check this, "
              "Problem) and what to do. Or its score. Y on the results switches too.",
              -1, false, NULL },
            [S_NAND] = { l[S_NAND],
              "Repairs and tools that write to the NAND, the DSi's internal storage. They have not been tested on a real "
              "DSi yet, so they are hidden while this is off. The checks and a NAND backup only read it.",
              -1, false, NULL },
        };
        switch (menu_pick("Settings", items, nand_here() ? S_COUNT : S_NAND, &sel, NULL))
        {
        case S_PRIVACY:
            app_privacy(!A.privacy);
            break;
        case S_THOROUGH:
            A.thorough = !A.thorough;
            break;
        case S_DIAG:
            diag_settings_menu();
            break;
        case S_UNLOCK:
            unlock_menu();
            break;
        case S_THEME:
            theme_menu();
            break;
        case S_LANG:
            lang_menu();
            break;
        case S_VIEW:
            A.set.plain = !A.set.plain;
            app_settings_save();
            break;
        case S_NAND:
            nand_tools_switch();
            break;
        default:
            return;
        }
    }
}
