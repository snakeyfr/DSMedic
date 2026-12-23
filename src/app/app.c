// DS Medic - entry point, splash screen, settings.
// SPDX-License-Identifier: MIT
#include "app.h"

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
    ui_text_center(SCR_TOP, &font_small, SCR_W / 2, 146, C_DIM, DM_EDITION_NAME);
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
        char l0[48], l1[48], l2[48], l3[48], l4[64], l5[48], l6[48], tl[40];
        snprintf(l0, sizeof(l0), "Privacy mode: %s", A.privacy ? "ON" : "OFF");
        snprintf(l1, sizeof(l1), "Thorough checks: %s", A.thorough ? "ON" : "OFF");
        snprintf(l2, sizeof(l2), "Verify DSiWare in NAND: %s", A.hash_dsiware ? "ON" : "OFF");
        snprintf(l3, sizeof(l3), "Diagnostics (%s)", A.set.diag_consent == DM_CONSENT_IN ? "ON" : "OFF");
        theme_label(tl, sizeof(tl));
        snprintf(l4, sizeof(l4), "Colours: %s", tl);
        snprintf(l5, sizeof(l5), "Results: %s", A.set.simple ? "In plain words" : "Detailed list");
        snprintf(l6, sizeof(l6), "Unlocked features (%s)", A.set.unlock == DM_CONSENT_IN ? "ON" : "OFF");
        menu_item items[] = {
            { l0,
              "ON: serial numbers, MAC address, IP address, network names and the user name are masked in reports "
              "(recommended when posting a report online).",
              -1, false, NULL },
            { l1,
              "ON: the NAND and storage checks also walk every folder and verify every file chain (slower). The "
              "Full Report asks each time.",
              -1, false, NULL },
            { l2,
              "ON: the NAND Health check also hashes every installed DSiWare title, not only system titles. Slower "
              "on a full NAND.",
              -1, A.basic, "Only used in DSi mode." },
            { l3,
              "Reports that help improve DS Medic: turn them on or off, see what they hold and where they go, or "
              "delete what this console sent.",
              -1, false, NULL },
            { l6,
              "New features before everybody gets them, when the DS Medic server has unlocked them for this console. "
              "Turn them off here, or see the number they go by.",
              -1, false, NULL },
            { l4,
              "Pick the colours of DS Medic. Console colour follows the favourite colour chosen in the console's own "
              "settings. The choice is kept on the card.",
              -1, false, NULL },
            { l5,
              "In plain words: after the checks, one word for each part of the console (Good, Check this, "
              "Problem) and what to do. Y on the results switches too.",
              -1, false, NULL },
        };
        int c = menu_pick("Settings", items, (int)DM_ARRAY_LEN(items), &sel, NULL);
        if (c < 0)
            return;
        if (c == 0)
            app_privacy(!A.privacy);
        else if (c == 1)
            A.thorough = !A.thorough;
        else if (c == 2)
            A.hash_dsiware = !A.hash_dsiware;
        else if (c == 3)
            diag_settings_menu();
        else if (c == 4)
            unlock_menu();
        else if (c == 5)
            theme_menu();
        else if (c == 6)
        {
            A.set.simple = !A.set.simple;
            app_settings_save();
        }
    }
}

static void basic_notice(void)
{
    char t[400];
    if (A.con.dsi_family)
        snprintf(t, sizeof(t),
                 "This %s is running DS Medic in DS mode, so the DSi features (NAND, cameras, DSi SD slot) cannot "
                 "be reached.\n\nThe Basic Health Check is used. For the full check, start DS Medic in DSi mode "
                 "(TWiLight Menu++ or Unlaunch).",
                 A.con.short_name);
    else
        snprintf(t, sizeof(t),
                 "A %s was detected. It has no NAND, cameras or SD slot, so DS Medic uses the stripped-down Basic "
                 "Health Check, plus every test that applies to this console.",
                 A.con.name);
    msg_box("Basic Health Check", t);
}

int main(int argc, char **argv)
{
    plat_init(argc, argv);
    A.boot_us = dm_time_us();
    A.privacy = true;
    app_settings_load();
    theme_apply(); // from a quick look at the firmware settings; again once they are checked
    app_random(&A.session, sizeof(A.session));
    splash_draw("Identifying your console...", 0);
    plat_frame();
    plat_snapshot("splash");
    app_identify();
    theme_apply();
    // short animated pause so the logo can be seen
    for (int f = 0; f < 50; f++)
    {
        if (f % 3 == 0)
            splash_draw(A.con.name[0] ? A.con.name : "Ready", f / 3);
        plat_frame();
        if (plat_in()->down & (K_A | K_B | K_START | K_TOUCH))
            break;
    }
    if (A.basic)
        basic_notice();
    repair_startup_check(); // an interrupted repair is undone first
    bootguard_startup();    // then TWiLight Menu++'s autorun is turned off again
    diag_startup();         // first start: the diagnostics question
    unlock_startup();
    whats_new_startup();    // after an update: what changed
    home_menu();
    plat_exit();
    return 0;
}
