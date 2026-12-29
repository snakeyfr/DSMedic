// DS Medic - Stuck Pixel Fixer.
//
// Flashes quickly changing colours over a dot that is stuck in one colour, as
// JScreenFix and similar tools for PC screens do. That this frees a dot is only
// known from what people say: no test was found that shows it, and the screens
// here say so. Nothing on the console is changed; the result goes into the
// repair log.
// SPDX-License-Identifier: MIT
#include "app.h"
#include "lang.h"

#include <stdio.h>
#include <string.h>

#define C_RED RGB15C(0xFF, 0x00, 0x00)
#define C_GREEN RGB15C(0x00, 0xFF, 0x00)
#define C_BLUE RGB15C(0x00, 0x00, 0xFF)

static const uint16_t k_cycle[] = { C_RED, C_GREEN, C_BLUE, C_WHITE, C_BLACK };
static const uint16_t k_find_bg[] = { C_BLACK, C_WHITE, C_RED, C_GREEN, C_BLUE };
static const char *const k_find_names[] = { N_("black"), N_("white"), N_("red"), N_("green"), N_("blue") };
static const int k_minutes[] = { 5, 10, 20, 30 };
static const char *const k_screen_names[] = { "Top screen", "Bottom screen", "Both screens" };
static const char *const k_area_names[] = { "Whole screen", "Small square" };

#define SQ 16 // size of the small square

typedef struct
{
    int screen; // 0 top, 1 bottom, 2 both
    int area;   // 0 whole screen, 1 small square
    int time;   // index into k_minutes
    int sx, sy; // small square, top left corner
} pf_opts;

static int pf_scr(const pf_opts *o)
{
    return o->screen == 1 ? SCR_BOT : SCR_TOP;
}

static const char k_title[] = "Stuck Pixel Fixer";

// Waits for one of the buttons on the bottom screen.
static uint32_t wait_for(const page_button *b, int n)
{
    uint32_t key;
    wait_release();
    do
        plat_frame();
    while (!(key = buttons_input(b, n)) && !plat_quit_requested());
    wait_release();
    return key;
}

static bool pf_warning(void)
{
    static const page_button k_buttons[] = { BACK_BUTTON, { K_A, "I understand", true } };
    top_page(k_title);
    ui_card(SCR_TOP, 6, 25, SCR_W - 12, 160);
    ui_icon(SCR_TOP, ICO_WARNING, UI_BIG, 14, 32, C_FAIL);
    ui_text_fit(SCR_TOP, &font_bold, 44, 37, SCR_W - 60, C_FAIL, "Photosensitivity warning");
    ui_text_box(SCR_TOP, 16, 62, SCR_W - 32, 120, C_TEXT,
                "The Stuck Pixel Fixer flashes bright colours many times a second. Do not use it if you, or anyone "
                "who can see the screen, has epilepsy or is sensitive to flashing lights.\n\nDo not watch it while "
                "it runs: put the console down with the screens facing away. Stop at once if you feel unwell.");
    bot_page();
    ui_card(SCR_BOT, 5, 5, SCR_W - 10, FOOT_Y - 9);
    ui_text_box(SCR_BOT, 14, 14, SCR_W - 28, FOOT_Y - 24, C_TEXT,
                "This flashes quickly changing colours over a dot that is stuck in one colour. Some people say that it "
                "freed theirs, but there is no proof that it helps.\n\nNothing on the console is changed.");
    buttons_draw(k_buttons, DM_ARRAY_LEN(k_buttons));
    plat_snapshot("pixel warning");
    return wait_for(k_buttons, DM_ARRAY_LEN(k_buttons)) == K_A;
}

// The next choice of a row.
static void pf_change(pf_opts *o, int row)
{
    if (row == 0)
        o->screen = (o->screen + 1) % (o->area == 1 ? 2 : 3); // a small square goes on one screen
    else if (row == 1)
    {
        o->area = !o->area;
        if (o->area == 1 && o->screen == 2)
            o->screen = 0;
    }
    else
        o->time = (o->time + 1) % (int)DM_ARRAY_LEN(k_minutes);
}

static bool pf_settings(pf_opts *o)
{
    static const page_button k_start = { K_START, "Start", true };
    static int sel;
    for (;;)
    {
        char minutes[32];
        phrase(minutes, sizeof(minutes), "%d minutes", k_minutes[o->time]);
        const menu_item items[] = {
            { .label = "Screen", .icon = ICO_DISPLAY, .sec = -1, .value = k_screen_names[o->screen],
              .desc = "Choose the screen with the stuck pixel. Both screens flash at once if you are not sure." },
            { .label = "Area", .icon = ICO_PIXEL, .sec = -1, .value = k_area_names[o->area],
              .desc = "Whole screen is the easiest. Small square flashes only a 16x16 square that you place over the "
                      "pixel; the rest of the screen stays dark." },
            { .label = "Time", .icon = ICO_CLOCK, .sec = -1, .value = minutes,
              .desc = "How long it runs. Nobody knows how long is enough, or if it helps at all. You can stop at any time "
                      "with B or START." },
        };
        const int i = menu_pick_ex(k_title, items, DM_ARRAY_LEN(items), &sel, NULL, &k_start);
        if (i < 0)
            return i == MENU_BUTTON;
        pf_change(o, i);
    }
}

// The screen without the square says what to do.
static void place_help(int scr, int bg)
{
    static const page_button k_buttons[] = { BACK_BUTTON, { K_X, "Colour", false }, { K_A, "Start", true } };
    char t[260];
    phrase(t, sizeof(t),
           scr == SCR_TOP ? "Move the frame on the bottom screen over the stuck pixel: touch it, or use the D-pad "
                            "(hold R to move faster).\n\nX: background colour (%s), to see the pixel better.\nA: start  "
                            "B: back"
                          : "Move the frame on the top screen over the stuck pixel with the D-pad (hold R to move "
                            "faster), or touch here at the same place.\n\nX: background colour (%s), to see the pixel "
                            "better.",
           k_find_names[bg]);
    if (scr == SCR_TOP)
    {
        top_describe(k_title, ICO_PIXEL, "Place the square", t, -1);
        return;
    }
    bot_page();
    ui_card(SCR_BOT, 5, 5, SCR_W - 10, FOOT_Y - 9);
    ui_text(SCR_BOT, &font_bold, 14, 10, C_ACC_L, "Place the square");
    ui_text_box(SCR_BOT, 14, 30, SCR_W - 28, FOOT_Y - 40, C_TEXT, t);
    buttons_draw(k_buttons, DM_ARRAY_LEN(k_buttons));
}

// Moves the square with the D-pad or the stylus.
static void place_move(pf_opts *o, bool square_at_top)
{
    const plat_input *in = plat_in();
    const int step = (in->held & K_R) ? 8 : 1;
    if (in->repeat & K_LEFT)
        o->sx -= step;
    if (in->repeat & K_RIGHT)
        o->sx += step;
    if (in->repeat & K_UP)
        o->sy -= step;
    if (in->repeat & K_DOWN)
        o->sy += step;
    if ((in->held & K_TOUCH) && !(square_at_top && in->py >= FOOT_Y)) // not on the buttons
    {
        o->sx = in->px - SQ / 2;
        o->sy = in->py - SQ / 2;
    }
    o->sx = DM_CLAMP(o->sx, 0, SCR_W - SQ);
    o->sy = DM_CLAMP(o->sy, 0, SCR_H - SQ);
}

// Lets the user put the small square over the stuck pixel.
static bool pf_place(pf_opts *o)
{
    const int scr = pf_scr(o), other = scr == SCR_TOP ? SCR_BOT : SCR_TOP;
    int bg = 0, shown = -1;
    wait_release();
    for (uint32_t f = 0;; f++)
    {
        if (bg != shown)
            place_help(other, bg);
        shown = bg;
        ui_clear(scr, k_find_bg[bg]);
        ui_frame(scr, o->sx - 1, o->sy - 1, SQ + 2, SQ + 2, f / 16 % 2 ? C_ACC : bg == 1 ? C_BLACK : C_WHITE);
        if (f == 0)
            plat_snapshot("pixel place");
        plat_frame();
        place_move(o, scr == SCR_TOP);
        const plat_input *in = plat_in();
        const bool tap = other == SCR_BOT && (in->down & K_TOUCH) && in->py >= FOOT_Y; // on a button
        if ((in->down & K_X) || (tap && in->px >= 85 && in->px < 171))
            bg = (bg + 1) % (int)DM_ARRAY_LEN(k_find_bg);
        const bool go = (in->down & K_A) || (tap && in->px >= 171);
        if (go || (in->down & K_B) || (tap && in->px < 85))
        {
            wait_release();
            return go;
        }
    }
}

static void pf_status(int scr, const pf_opts *o, uint32_t left_s)
{
    char b[64];
    if (scr == SCR_TOP)
        top_page(k_title);
    else
        bot_page();
    ui_card(scr, 14, 30, SCR_W - 28, 130);
    ui_text_center(scr, &font_bold, SCR_W / 2, 38, C_ACC_L, "Stuck Pixel Fixer running");
    snprintf(b, sizeof(b), "%02lu:%02lu", (unsigned long)(left_s / 60), (unsigned long)(left_s % 60));
    ui_text_center(scr, &font_huge, SCR_W / 2, 58, C_TEXT, b);
    phrase(b, sizeof(b), "%s, %s", k_screen_names[o->screen], o->area ? "small square" : "whole screen");
    ui_text_center(scr, &font_small, SCR_W / 2, 98, C_DIM, b);
    ui_text_center(scr, &font_text, SCR_W / 2, 114, C_WARN, "Look away from the flashing screen.");
    ui_text_center(scr, &font_small, SCR_W / 2, 136, C_DIM, "B or START: stop");
}

// Flashes until the time is up (true) or the user stops it (false).
static bool pf_run(const pf_opts *o, uint32_t *ran_s)
{
    uint64_t total = (uint64_t)k_minutes[o->time] * 60u * 1000000u;
    int scr = pf_scr(o), other = scr == SCR_TOP ? SCR_BOT : SCR_TOP;
    bool both = o->screen == 2;
    if (o->area == 1)
        ui_clear(scr, C_BLACK);
    uint64_t t0 = dm_time_us();
    uint32_t f = 0, shown = 0xFFFFFFFFu;
    bool done = false;
    wait_release();
    for (;;)
    {
        uint64_t el = dm_time_us() - t0;
        if (el >= total)
        {
            done = true;
            break;
        }
        uint16_t c = k_cycle[f % DM_ARRAY_LEN(k_cycle)];
        if (o->area == 1)
            ui_rect(scr, o->sx, o->sy, SQ, SQ, c);
        else
        {
            ui_clear(scr, c);
            if (both)
                ui_clear(other, k_cycle[(f + 2) % DM_ARRAY_LEN(k_cycle)]);
        }
        uint32_t left = (uint32_t)((total - el + 999999u) / 1000000u);
        if (!both && left != shown)
        {
            pf_status(other, o, left);
            shown = left;
        }
        if (f == 0)
            plat_snapshot("pixel run");
        plat_frame();
        f++;
        const plat_input *in = plat_in();
        if (in->down & (K_B | K_START | K_TOUCH))
            break;
    }
    *ran_s = (uint32_t)((dm_time_us() - t0) / 1000000u);
    wait_release();
    return done;
}

bool pixel_fixer(void)
{
    if (!pf_warning())
        return false;
    static pf_opts o = { 2, 0, 1, (SCR_W - SQ) / 2, (SCR_H - SQ) / 2 };
    for (;;)
    {
        if (!pf_settings(&o))
            return false;
        if (o.area == 1 && !pf_place(&o))
            continue;
        break;
    }
    uint32_t ran = 0;
    bool done = pf_run(&o, &ran);
    char where[64];
    phrase(where, sizeof(where), "%s, %s", k_screen_names[o.screen], o.area ? "small square" : "whole screen");
    char t[300];
    phrase(t, sizeof(t), "%s after %lu min %02lu s (%s).\n\nIs the stuck pixel gone?",
           done ? "Finished" : "Stopped", (unsigned long)(ran / 60), (unsigned long)(ran % 60), where);
    bool gone = ask_yes_no("Stuck Pixel Fixer", t, "It's gone", "Still there");
    if (gone)
    {
        repair_log(ST_PASS, "Stuck Pixel Fixer: %s for %lu min: the user says that the dot is gone", where,
                   (unsigned long)((ran + 30) / 60));
        msg_box("The dot is gone", "Good to hear. If it comes back, you can run the fixer again.");
    }
    else
    {
        repair_log(ST_INFO, "Stuck Pixel Fixer: %s for %lu min: the dot is still there", where,
                   (unsigned long)((ran + 30) / 60));
        msg_box("Still there",
                "You can run it again for longer, but there is no proof that it helps. Only a new screen surely removes "
                "the dot.\n\nOne or two dots are common on LCD screens and do not get more, says Nintendo.");
    }
    return gone;
}
