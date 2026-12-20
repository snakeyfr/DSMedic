// DS Medic - Stuck Pixel Fixer.
//
// A stuck pixel stays lit in one colour because one of its sub-pixels no
// longer switches. Driving it through quickly changing colours for a while
// sometimes frees it. Dead pixels (always dark) cannot be helped this way.
// Nothing on the console is changed; the result goes into the repair log.
// SPDX-License-Identifier: MIT
#include "app.h"

#include <stdio.h>
#include <string.h>

#define C_RED RGB15C(0xFF, 0x00, 0x00)
#define C_GREEN RGB15C(0x00, 0xFF, 0x00)
#define C_BLUE RGB15C(0x00, 0x00, 0xFF)

static const uint16_t k_cycle[] = { C_RED, C_GREEN, C_BLUE, C_WHITE, C_BLACK };
static const uint16_t k_find_bg[] = { C_BLACK, C_WHITE, C_RED, C_GREEN, C_BLUE };
static const char *const k_find_names[] = { "black", "white", "red", "green", "blue" };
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

static int draw_wrapped(int scr, int x, int y, int cols, int max_lines, uint16_t col, const char *text)
{
    char lines[12][64];
    int n = ui_wrap(text, cols, lines, max_lines < 12 ? max_lines : 12);
    for (int i = 0; i < n; i++)
        ui_text(scr, &font_small, x, y + i * 11, col, lines[i]);
    return n;
}

static bool pf_warning(void)
{
    top_header();
    ui_round_rect(SCR_TOP, 6, 58, SCR_W - 12, 130, C_PANEL);
    ui_text_center(SCR_TOP, &font_bold, SCR_W / 2, 61, C_FAIL, G_WARN " Photosensitivity warning " G_WARN);
    draw_wrapped(SCR_TOP, 12, 80, 38, 9, C_TEXT,
                 "The Stuck Pixel Fixer flashes bright colours many times a second. Do not use it if you, or anyone "
                 "who can see the screen, has epilepsy or is sensitive to flashing lights.\n\nDo not watch it while "
                 "it runs: put the console down with the screens facing away. Stop at once if you feel unwell.");

    ui_clear(SCR_BOT, C_BG);
    bot_title("Stuck Pixel Fixer", "");
    draw_wrapped(SCR_BOT, 8, 24, 40, 10, C_TEXT,
                 "A stuck pixel is lit in one colour all the time. Flashing colours over it for a while can free "
                 "it. Dead pixels (always dark) cannot be fixed this way.\n\nNothing on the console is changed.");
    bot_button(14, 146, 108, 28, "A: I understand", true);
    bot_button(134, 146, 108, 28, "B: Back", false);
    bot_footer("A: continue  B: back");
    plat_snapshot("pixel warning");
    wait_release();
    for (;;)
    {
        plat_frame();
        const plat_input *in = plat_in();
        if ((in->down & K_A) || hit(14, 146, 108, 28))
        {
            wait_release();
            return true;
        }
        if ((in->down & K_B) || hit(134, 146, 108, 28))
        {
            wait_release();
            return false;
        }
    }
}

#define PS_Y0 30
#define PS_ROW 26

static void pf_settings_draw(const pf_opts *o, int row)
{
    top_header();
    ui_round_rect(SCR_TOP, 6, 58, SCR_W - 12, 130, C_PANEL);
    ui_text(SCR_TOP, &font_bold, 12, 61, C_PINK_L, "Stuck Pixel Fixer");
    const char *help;
    if (row == 0)
        help = "Choose the screen with the stuck pixel. Both screens flash at once if you are not sure.";
    else if (row == 1)
        help = "Whole screen is the easiest. Small square flashes only a 16x16 square that you place over the "
               "pixel; the rest of the screen stays dark.";
    else
        help = "Some stuck pixels recover within minutes, others need several runs, and some never do. You can "
               "stop at any time with B or START.";
    draw_wrapped(SCR_TOP, 12, 80, 38, 6, C_TEXT, help);
    draw_wrapped(SCR_TOP, 12, 152, 38, 3, C_DIM, "Look away from the screens while it runs.");

    ui_clear(SCR_BOT, C_BG);
    bot_title("Stuck Pixel Fixer", "Settings");
    static const char *const labels[3] = { "Screen", "Area", "Time" };
    for (int r = 0; r < 3; r++)
    {
        int y = PS_Y0 + r * PS_ROW;
        bool on = r == row;
        if (on)
            ui_round_rect(SCR_BOT, 4, y - 3, SCR_W - 8, 20, C_SEL);
        ui_text(SCR_BOT, &font_bold, 12, y, on ? C_WHITE : C_TEXT, labels[r]);
        char v[32];
        if (r == 0)
            snprintf(v, sizeof(v), "%s", k_screen_names[o->screen]);
        else if (r == 1)
            snprintf(v, sizeof(v), "%s", k_area_names[o->area]);
        else
            snprintf(v, sizeof(v), "%d minutes", k_minutes[o->time]);
        ui_text(SCR_BOT, &font_small, 96, y + 2, on ? C_PINK_L : C_DIM, G_LEFT);
        ui_text_center(SCR_BOT, &font_small, 170, y + 2, on ? C_WHITE : C_TEXT, v);
        ui_text(SCR_BOT, &font_small, 238, y + 2, on ? C_PINK_L : C_DIM, G_RIGHT);
    }
    bot_button(14, 146, 108, 28, "A: Start", true);
    bot_button(134, 146, 108, 28, "B: Back", false);
    bot_footer(G_UP G_DOWN ": choose  " G_LEFT G_RIGHT ": change  A: start");
    plat_snapshot("pixel settings");
}

static void pf_change(pf_opts *o, int row, int d)
{
    if (row == 0)
    {
        int n = o->area == 1 ? 2 : 3; // a small square goes on one screen
        o->screen = (o->screen + d + n) % n;
    }
    else if (row == 1)
    {
        o->area = !o->area;
        if (o->area == 1 && o->screen == 2)
            o->screen = 0;
    }
    else
        o->time = (o->time + d + 4) % 4;
}

static bool pf_settings(pf_opts *o)
{
    int row = 0;
    bool redraw = true;
    wait_release();
    for (;;)
    {
        if (redraw)
        {
            pf_settings_draw(o, row);
            redraw = false;
        }
        plat_frame();
        const plat_input *in = plat_in();
        if (in->repeat & K_DOWN)
            row = (row + 1) % 3, redraw = true;
        if (in->repeat & K_UP)
            row = (row + 2) % 3, redraw = true;
        if (in->repeat & K_RIGHT)
            pf_change(o, row, 1), redraw = true;
        if (in->repeat & K_LEFT)
            pf_change(o, row, -1), redraw = true;
        if ((in->down & K_TOUCH) && in->py >= PS_Y0 - 3 && in->py < PS_Y0 - 3 + 3 * PS_ROW)
        {
            int r = (in->py - (PS_Y0 - 3)) / PS_ROW;
            if (r == row)
                pf_change(o, row, in->px < 128 ? -1 : 1);
            row = r;
            redraw = true;
        }
        if ((in->down & K_A) || hit(14, 146, 108, 28))
        {
            wait_release();
            return true;
        }
        if ((in->down & K_B) || hit(134, 146, 108, 28))
        {
            wait_release();
            return false;
        }
    }
}

// Lets the user put the small square over the stuck pixel.
static bool pf_place(pf_opts *o)
{
    int scr = pf_scr(o), other = scr == SCR_TOP ? SCR_BOT : SCR_TOP;
    int bg = 0;
    bool redraw = true;
    uint32_t f = 0;
    wait_release();
    for (;;)
    {
        o->sx = DM_CLAMP(o->sx, 0, SCR_W - SQ);
        o->sy = DM_CLAMP(o->sy, 0, SCR_H - SQ);
        if (redraw)
        {
            if (other == SCR_TOP)
            {
                top_header();
                ui_round_rect(SCR_TOP, 6, 58, SCR_W - 12, 130, C_PANEL);
                ui_text(SCR_TOP, &font_bold, 12, 61, C_PINK_L, "Place the square");
                char b[200];
                snprintf(b, sizeof(b),
                         "Move the pink frame on the bottom screen over the stuck pixel: touch it, or use the D-pad "
                         "(hold R to move faster).\n\nX: background colour (%s), to see the pixel better.\nA: start  "
                         "B: back",
                         k_find_names[bg]);
                draw_wrapped(SCR_TOP, 12, 80, 38, 9, C_TEXT, b);
            }
            else
            {
                ui_clear(SCR_BOT, C_BG);
                bot_title("Place the square", "");
                char b[220];
                snprintf(b, sizeof(b),
                         "Move the pink frame on the top screen over the stuck pixel with the D-pad (hold R to move "
                         "faster), or touch here at the same place.\n\nX: background colour (%s), to see the pixel "
                         "better.",
                         k_find_names[bg]);
                draw_wrapped(SCR_BOT, 8, 24, 40, 8, C_TEXT, b);
                bot_button(14, 146, 108, 28, "A: Start", true);
                bot_button(134, 146, 108, 28, "B: Back", false);
                bot_footer("D-pad/touch: move  X: colour  A: start");
            }
            redraw = false;
        }
        ui_clear(scr, k_find_bg[bg]);
        uint16_t fc = (f / 16) % 2 ? C_PINK : (bg == 1 ? C_BLACK : C_WHITE);
        ui_frame(scr, o->sx - 1, o->sy - 1, SQ + 2, SQ + 2, fc);
        if (f == 0)
            plat_snapshot("pixel place");
        plat_frame();
        f++;
        const plat_input *in = plat_in();
        int step = (in->held & K_R) ? 8 : 1;
        if (in->repeat & K_LEFT)
            o->sx -= step;
        if (in->repeat & K_RIGHT)
            o->sx += step;
        if (in->repeat & K_UP)
            o->sy -= step;
        if (in->repeat & K_DOWN)
            o->sy += step;
        if (in->down & K_X)
        {
            bg = (bg + 1) % (int)DM_ARRAY_LEN(k_find_bg);
            redraw = true;
        }
        bool on_buttons = other == SCR_BOT && in->py >= 140;
        if ((in->held & K_TOUCH) && !on_buttons)
        {
            o->sx = in->px - SQ / 2;
            o->sy = in->py - SQ / 2;
        }
        if ((in->down & K_A) || (other == SCR_BOT && hit(14, 146, 108, 28)))
        {
            wait_release();
            return true;
        }
        if ((in->down & K_B) || (other == SCR_BOT && hit(134, 146, 108, 28)))
        {
            wait_release();
            return false;
        }
    }
}

static void pf_status(int scr, const pf_opts *o, uint32_t left_s)
{
    if (scr == SCR_TOP)
    {
        top_header();
        ui_round_rect(SCR_TOP, 6, 58, SCR_W - 12, 130, C_PANEL);
    }
    else
    {
        ui_clear(SCR_BOT, C_BG);
        bot_title("Stuck Pixel Fixer", "");
        bot_footer("B or START: stop");
    }
    int y = scr == SCR_TOP ? 66 : 34;
    ui_text_center(scr, &font_bold, SCR_W / 2, y, C_PINK_L, "Stuck Pixel Fixer running");
    char b[48];
    snprintf(b, sizeof(b), "%02lu:%02lu left", (unsigned long)(left_s / 60), (unsigned long)(left_s % 60));
    ui_text_center(scr, &font_big, SCR_W / 2, y + 22, C_TEXT, b);
    snprintf(b, sizeof(b), "%s, %s", k_screen_names[o->screen], o->area ? "small square" : "whole screen");
    ui_text_center(scr, &font_small, SCR_W / 2, y + 50, C_DIM, b);
    ui_text_center(scr, &font_small, SCR_W / 2, y + 64, C_DIM, "Look away from the flashing screen.");
    ui_text_center(scr, &font_small, SCR_W / 2, y + 78, C_DIM, "B or START: stop");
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
    snprintf(where, sizeof(where), "%s, %s", k_screen_names[o.screen], o.area ? "small square" : "whole screen");
    char t[300];
    snprintf(t, sizeof(t), "%s after %lu min %02lu s (%s).\n\nIs the stuck pixel gone?",
             done ? "Finished" : "Stopped", (unsigned long)(ran / 60), (unsigned long)(ran % 60), where);
    bool gone = ask_yes_no("Stuck Pixel Fixer", t, "It's gone", "Still there");
    if (gone)
    {
        repair_log(ST_PASS, "Stuck Pixel Fixer: %s for %lu min: the stuck pixel recovered", where,
                   (unsigned long)((ran + 30) / 60));
        msg_box("Pixel recovered",
                "Good news! If the pixel gets stuck again, run the fixer again: pixels that recovered once often "
                "recover again.");
    }
    else
    {
        repair_log(ST_INFO, "Stuck Pixel Fixer: %s for %lu min: the pixel is still stuck", where,
                   (unsigned long)((ran + 30) / 60));
        msg_box("Still stuck",
                "Try again for longer (20 or 30 minutes), a few times. Some stuck pixels only recover after several "
                "runs, and some never do.\n\nA pixel that is always dark is dead: only a new screen fixes that.");
    }
    return gone;
}
