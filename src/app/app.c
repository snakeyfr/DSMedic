// DS Medic - entry point, splash screen, settings.
// SPDX-License-Identifier: MIT
#include "app.h"
#include "lang.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// ---------------------------------------------------------------------------
// splash

static void splash_draw(const char *status, int beat)
{
    ui_clear(SCR_TOP, C_BG);
    ui_gradient_v(SCR_TOP, 0, 0, SCR_W, SCR_H, C_HEADER, C_BG);
    ui_image_draw(SCR_TOP, &img_badge_big, (SCR_W - img_badge_big.w) / 2, 26);
    ui_image_draw(SCR_TOP, &img_logo, (SCR_W - img_logo.w) / 2, 92);
    int w = ui_text_width(&font_bold, DM_EDITION_NAME) + 16;
    ui_round_rect(SCR_TOP, (SCR_W - w) / 2, 140, w, 17, C_PANEL);
    ui_text_center(SCR_TOP, &font_bold, SCR_W / 2, 142, DM_EDITION_COLOR, DM_EDITION_NAME);
    ui_text_center(SCR_TOP, &font_small, SCR_W / 2, 160, C_DIMMER, "Version " DM_VERSION_STR);

    ui_clear(SCR_BOT, C_BG);
    // heartbeat line
    int y0 = 80;
    ui_hline(SCR_BOT, 20, y0, 216, C_ACC_D);
    static const int8_t wave[] = { 0, 0, -3, 4, -18, 22, -8, 0, 3, 0 };
    int x = 20 + (beat * 4) % 176;
    for (unsigned i = 1; i < sizeof(wave); i++)
        ui_line(SCR_BOT, x + (int)(i - 1) * 4, y0 + wave[i - 1], x + (int)i * 4, y0 + wave[i], C_ACC);
    ui_text_center(SCR_BOT, &font_bold, SCR_W / 2, 112, C_TEXT, status);
    ui_text_center(SCR_BOT, &font_small, SCR_W / 2, 170, C_DIMMER, "Checks only read " G_BULLET " repairs ask first");
}

// ---------------------------------------------------------------------------
// settings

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

// The Basic Health Check: at the first start with this card, or whenever a
// start in DSi mode would do more.
static void basic_notice(void)
{
    char t[480];
    bool more = A.con.dsi_family && !DM_DS_ONLY;
    if (!A.basic || A.hw.dsi_mode || (!more && A.set.last_version[0]))
        return;
    if (more)
        phrase(t, sizeof(t),
               "This %s is running DS Medic in DS mode, so the DSi features (NAND, cameras, DSi SD slot) cannot "
               "be reached.\n\nThe Basic Health Check is used. For the full check, start DS Medic in DSi mode "
               "(%s).",
               A.con.short_name, A.fc.dsi_mode ? "your DSpico can do that" : "TWiLight Menu++ or Unlaunch");
    else if (A.con.dsi_family)
        phrase(t, sizeof(t),
               "This is the Flashcart build: on your %s it checks everything that a DS has too.\n\n%s",
               A.con.short_name,
               A.fc.dsi_mode ? "Your card is a DSpico: its own build of DS Medic checks the whole console. "
                               "More > Updates gets it."
                             : "For the NAND, the cameras and the SD slot, start DS Medic's TWiLight Menu++ build "
                               "from the console's SD card, or the DSpico build from a DSpico.");
    else
        phrase(t, sizeof(t),
               "A %s was detected. It has no NAND, cameras or SD slot, so DS Medic uses the stripped-down Basic "
               "Health Check, plus every test that applies to this console.",
               A.con.name);
    msg_box("Basic Health Check", t);
}

// The Flashcart build in DSi mode: another build does more here, and is one
// download away.
static void build_notice(void)
{
    const char *name, *better = build_better(&name);
    if (!better || !A.hw.dsi_mode || A.set.no_build_notice)
        return;
    bool sd = app_on_dsi_sd();
    char t[400], get[40];
    phrase(t, sizeof(t), "DSi mode detected on %s. This Flashcart build only has the DS features.\n\n%s the %s: it "
                         "has the DSi features too%s.",
           sd ? "the console's own SD card" : "a flashcart",
           sd              ? "Please get"
           : A.fc.dsi_mode ? "Your card is a DSpico, so please get"
                           : "If this is a DSpico, please get",
           name, sd ? "" : ", and still works in DS mode");
    phrase(get, sizeof(get), "Get the %s", name);
    int c = ask_choice3("DSi mode detected", t, get, "Don't show this again", "Not now");
    if (c == 0)
        build_get(better, name);
    else if (c == 1)
    {
        A.set.no_build_notice = true;
        app_settings_save();
    }
}

int main(int argc, char **argv)
{
    plat_init(argc, argv);
    A.boot_us = dm_time_us();
    A.privacy = true;
    app_settings_load();
    theme_apply(); // from a quick look at the firmware settings; again once they are checked
    lang_apply();
    app_random(&A.session, sizeof(A.session));
    splash_draw("Identifying your console...", 0);
    plat_frame();
    plat_snapshot("splash");
    app_identify();
    theme_apply();
    lang_apply();
    // short animated pause so the logo can be seen
    for (int f = 0; f < 50; f++)
    {
        if (f % 3 == 0)
            splash_draw(A.con.name[0] ? A.con.name : "Ready", f / 3);
        plat_frame();
        if (plat_in()->down & (K_A | K_B | K_START | K_TOUCH))
            break;
    }
    basic_notice();
    repair_startup_check(); // an interrupted repair is undone first
    bootguard_startup();    // then TWiLight Menu++'s autorun is turned off again
    build_notice();
    if (!A.leave)
    {
        diag_startup(); // first start: the diagnostics question
        unlock_startup();
        whats_new_startup(); // after an update: what changed
        home_menu();
    }
    plat_exit();
    return 0;
}
