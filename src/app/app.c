// DS Medic - where it starts: the first screen, what is said or asked at the
// start, and then the start screen (menus/home.c).
// SPDX-License-Identifier: MIT
#include "app.h"
#include "lang.h"

dm_app A;

// ---------------------------------------------------------------------------
// splash

static void splash_draw(const char *status, int beat)
{
    ui_clear(SCR_TOP, C_BG);
    ui_gradient_v(SCR_TOP, 0, 0, SCR_W, SCR_H, C_HEADER, C_BG);
    ui_image_draw(SCR_TOP, &img_badge_big, (SCR_W - img_badge_big.w) / 2, 26);
    ui_image_draw(SCR_TOP, &img_logo, (SCR_W - img_logo.w) / 2, 92);
    int w = ui_text_width(&font_bold, DM_EDITION_NAME) + 16;
    ui_round_rect(SCR_TOP, (SCR_W - w) / 2, 140, w, 17, DM_EDITION_COLOR);
    ui_text_center(SCR_TOP, &font_bold, SCR_W / 2, 142, C_BLACK, DM_EDITION_NAME);
    char version[40];
    phrase(version, sizeof(version), "Version %s", DM_VERSION_STR);
    ui_text_center(SCR_TOP, &font_small, SCR_W / 2, 160, C_DIM, version);

    ui_clear(SCR_BOT, C_BG);
    // heartbeat line
    int y0 = 80;
    ui_hline(SCR_BOT, 20, y0, 216, C_ACC_D);
    static const int8_t wave[] = { 0, 0, -3, 4, -18, 22, -8, 0, 3, 0 };
    int x = 20 + (beat * 4) % 176;
    for (unsigned i = 1; i < sizeof(wave); i++)
        ui_line(SCR_BOT, x + (int)(i - 1) * 4, y0 + wave[i - 1], x + (int)i * 4, y0 + wave[i], C_ACC);
    ui_text_center(SCR_BOT, &font_bold, SCR_W / 2, 112, C_TEXT, status);
    ui_text_center(SCR_BOT, &font_small, SCR_W / 2, 170, C_DIM, "Checks only read " G_BULLET " repairs ask first");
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
    unlock_load(); // before the colours: some have to be unlocked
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
