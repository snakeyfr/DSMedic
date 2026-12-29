// DS Medic - where it starts: the first screen, what is said or asked at the
// start, and then the start screen (tabs/tabs.c).
// SPDX-License-Identifier: MIT
#include "app.h"
#include "lang.h"

dm_app A;

// ---------------------------------------------------------------------------
// the first screen

static void splash_top(void)
{
    char version[40];
    ui_page(SCR_TOP);
    ui_badge(SCR_TOP, (SCR_W - 64) / 2, 26, 64);
    ui_logo(SCR_TOP, SCR_W / 2, 100);
    const int w = ui_width(&font_bold, DM_EDITION_NAME) + 22;
    ui_round(SCR_TOP, (SCR_W - w) / 2, 134, w, 19, 9, DM_EDITION_COLOR);
    ui_text_inside(SCR_TOP, &font_bold, (SCR_W - w) / 2, 134, w, 19, C_BLACK, DM_EDITION_NAME);
    phrase(version, sizeof(version), "Version %s", DM_VERSION_STR);
    ui_text_center(SCR_TOP, &font_small, SCR_W / 2, 162, C_DIM, version);
}

// A line that beats like the one on a heart monitor, until the console is known. Then the console comes up.
static void splash_bottom(const char *status, int beat)
{
    static const int8_t k_wave[] = { 0, 0, -3, 4, -18, 22, -8, 0, 3, 0 };
    bot_page();
    if (A.identified)
        art_console(SCR_BOT, (SCR_W - 112) / 2, 8, 112, NULL, NULL, NULL);
    else
    {
        ui_hline(SCR_BOT, 20, 72, 216, C_LINE);
        const int x = 20 + beat * 4 % 176;
        for (int i = 1; i < (int)sizeof(k_wave); i++)
            ui_line(SCR_BOT, x + (i - 1) * 4, 72 + k_wave[i - 1], x + i * 4, 72 + k_wave[i], C_ACC);
    }
    ui_text_center(SCR_BOT, &font_bold, SCR_W / 2, 146, C_TEXT, status);
    ui_text_center(SCR_BOT, &font_small, SCR_W / 2, 168, C_DIM, "Checks only read " G_BULLET " repairs ask first");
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
    splash_top();
    splash_bottom("Identifying your console...", 12);
    plat_frame();
    plat_snapshot("splash");
    app_identify();
    unlock_load(); // before the colours: some have to be unlocked
    theme_apply();
    lang_apply();
    splash_top();
    splash_bottom(A.con.name[0] ? A.con.name : "Ready", 0);
    // a short pause, so that the logo can be seen
    for (int f = 0; f < 50; f++)
    {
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
        start_screen();
    }
    plat_exit();
    return 0;
}
