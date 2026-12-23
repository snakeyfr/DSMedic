// DS Medic - the start screen: seven big buttons, and "More" with the rest.
//
// Every menu here is a table: what the button says and which function it
// opens. menu_open() opens it and asks "Upload info?" afterwards when a check
// gave new results.
// SPDX-License-Identifier: MIT
#include "app.h"
#include "lang.h"

#include <stdio.h>
#include <string.h>

void menu_open(void (*open)(void), const char *key)
{
    uint32_t gen = A.result_gen;
    open();
    if (A.leave)
        return;
    if (A.result_gen != gen && key)
        diag_after_test(key);
    unlock_tell(); // what the server has unlocked, when it said so on the way
}

static void leave(void)
{
    A.leave = ask_yes_no("Exit", "Leave DS Medic and return to the loader?", "Exit", "Stay");
}

// ---------------------------------------------------------------------------
// More

static const app_tile k_more[] = {
    { .label = "Install Tools", .note = "homebrew apps", .icon = ICO_DOWNLOAD, .open = tools_menu, .key = "tools",
      .desc = "Tools and replacement files from the DS Medic server. Each file is checked before it goes on the "
              "card. Tools that change the NAND are marked as experimental." },
    { .label = "Updates", .name = "Check for Updates", .note = "newer version?", .icon = ICO_UPDATE,
      .open = update_check,
      .desc = "Looks for a newer DS Medic. Nothing is installed until you say so." },
    { .label = "Settings", .note = "language, look", .icon = ICO_GEAR, .open = settings_menu,
      .desc = "Language, colours, privacy, how the checks work, and a switch for everything that goes online." },
    { .label = "Feedback", .name = "Send Feedback", .note = "tell us", .icon = ICO_SPEECH, .open = feedback_menu,
      .desc = "Tell us about a problem, an idea or what you like. DS Medic keeps getting better with it. You type it "
              "on the touch screen and read it before it goes." },
    { .label = "About", .note = "news, AI notice", .icon = ICO_ABOUT, .open = about_menu,
      .desc = "What is new, how DS Medic is made and how AI helps, and its pages for your phone." },
    { .label = "Exit", .note = "leave DS Medic", .icon = ICO_EXIT, .open = leave,
      .desc = "Back to the loader. B on the start screen does the same." },
};

static void more_top(int i)
{
    const app_tile *t = &k_more[i];
    top_describe(t->name ? t->name : t->label, t->desc, -1);
}

static void more_menu(void)
{
    static int sel;
    while (!A.leave)
    {
        int c = tiles_pick("More", k_more, DM_ARRAY_LEN(k_more), 2, false, &sel, more_top, NULL);
        if (c < 0)
            return;
        menu_open(k_more[c].open, k_more[c].key);
    }
}

// ---------------------------------------------------------------------------
// the start screen

static app_tile g_home[] = {
    { .label = "Quick Health Check", .note = "Start here: about a minute", .icon = ICO_HEART, .open = quick_check,
      .key = "quick", .desc = "Checks the whole console in about a minute and gives it a health score." },
    { .label = "Battery Test", .name = "Battery Health Test", .note = "2 minutes", .icon = ICO_BATTERY,
      .secs = SEC_BIT(SEC_POWER), .open = battery_health_test, .key = "battery",
      .desc = "A guided 2 minute test: at rest, under load, and a clear verdict." },
    { .label = "All Tests", .note = "one by one", .icon = ICO_TESTS, .open = tests_menu,
      .desc = "Each part on its own: screens, buttons, sound, card, NAND and more." },
    { .label = "Repair Mode", .note = "fix problems", .icon = ICO_WRENCH, .open = repair_mode, .key = "repair",
      .desc = "Fixes what the checks find, and asks first. NAND repairs are experimental." },
    { .label = "System Info", .note = "every detail", .icon = ICO_CONSOLE, .open = sysinfo_screen, .key = "sysinfo",
      .desc = "Every detail that DS Medic can read about your console." },
    { .label = "Reports", .note = "save or send", .icon = ICO_REPORT, .open = reports_menu,
      .desc = "Save a full report, send your results, or show them to a phone." },
    { .label = "More", .note = "tools, settings", .icon = ICO_DOTS, .open = more_menu,
      .desc = "Tools to install, updates, settings, feedback, about DS Medic, and exit." },
};

// The parts of the console, each in the colour of its last result. Returns
// how many of them were checked, *all: of how many.
static int draw_parts(int y, int *all)
{
    static const struct
    {
        uint8_t icon, sec;
        bool dsi; // only in DSi mode
    } k_parts[] = {
        { ICO_NAND, SEC_NAND, true },        { ICO_SD, SEC_STORAGE, false },   { ICO_CHIP, SEC_FIRMWARE, false },
        { ICO_BATTERY, SEC_POWER, false },   { ICO_CLOCK, SEC_CLOCK, false },  { ICO_MEMORY, SEC_MEMORY, false },
        { ICO_TOUCH, SEC_TOUCH, false },     { ICO_BUTTONS, SEC_INPUT, false }, { ICO_DISPLAY, SEC_DISPLAY, false },
        { ICO_AUDIO, SEC_AUDIO, false },     { ICO_CAMERA, SEC_CAMERA, true }, { ICO_WIFI, SEC_WIFI, false },
    };
    int n = 0, checked = 0, pitch = 20;
    for (unsigned i = 0; i < DM_ARRAY_LEN(k_parts); i++)
        n += !(k_parts[i].dsi && A.basic);
    int x = (SCR_W - n * pitch + pitch - UI_ICON) / 2;
    for (unsigned i = 0; i < DM_ARRAY_LEN(k_parts); i++)
    {
        if (k_parts[i].dsi && A.basic)
            continue;
        const dm_section *s = &A.sec[k_parts[i].sec];
        ui_icon(SCR_TOP, k_parts[i].icon, x, y, s->ran ? ui_status_color(s->status) : C_DIMMER, C_BG);
        checked += s->ran;
        x += pitch;
    }
    *all = n;
    return checked;
}

static void home_top(int idx)
{
    const app_tile *t = &g_home[idx];
    top_header();
    top_identity(57);
    int fails = 0, overall = app_overall(&fails), all, checked = draw_parts(124, &all);
    ui_round_rect(SCR_TOP, 6, 84, SCR_W - 12, 36, C_PANEL);
    if (overall >= 0)
    {
        uint16_t col = ui_score_color(overall);
        char b[24];
        snprintf(b, sizeof(b), "%d", overall);
        int x = ui_text(SCR_TOP, &font_big, 16, 92, col, b);
        ui_text(SCR_TOP, &font_small, x + 2, 100, C_DIM, "/100");
        ui_text(SCR_TOP, &font_bold, 88, 88, col, dm_verdict(overall));
        phrase(b, sizeof(b), "%d of %d checked", checked, all);
        ui_text_right(SCR_TOP, &font_small, 240, 90, C_DIM, b);
        ui_bar(SCR_TOP, 88, 104, 152, 8, overall, col, C_PANEL2);
    }
    else
    {
        ui_text_center(SCR_TOP, &font_bold, SCR_W / 2, 88, C_TEXT, "No health score yet");
        ui_text_center(SCR_TOP, &font_small, SCR_W / 2, 104, C_DIM,
                       A.basic ? "Tap Basic Health Check to get one" : "Tap Quick Health Check to get one");
    }
    ui_round_rect(SCR_TOP, 6, 145, SCR_W - 12, 43, C_PANEL);
    ui_text(SCR_TOP, &font_bold, 14, 148, C_ACC_L, t->name ? t->name : t->label);
    char lines[2][64];
    int n = ui_wrap(t->desc, 39, lines, 2);
    for (int i = 0; i < n; i++)
        ui_text(SCR_TOP, &font_small, 14, 163 + i * 11, C_TEXT, lines[i]);
}

void home_menu(void)
{
    static const menu_footer k_diag_button = { "SELECT: Send device diagnostics info?", K_SELECT };
    int sel = 0;
    if (A.basic)
    {
        g_home[0].label = "Basic Health Check";
        g_home[0].desc = "Checks this console in under a minute and gives it a health score.";
        g_home[0].note = "Start here: under a minute";
    }
    unlock_tell();
    while (!A.leave)
    {
        int c = tiles_pick("DS Medic", g_home, DM_ARRAY_LEN(g_home), 2, true, &sel, home_top, &k_diag_button);
        if (c == MENU_FOOTER)
            menu_open(diag_menu, NULL);
        else if (c < 0)
            leave(); // B
        else
            menu_open(g_home[c].open, g_home[c].key);
    }
}
