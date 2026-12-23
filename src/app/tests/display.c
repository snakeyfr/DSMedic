// DS Medic - the display test: colours, patterns, dead pixels and the
// backlight.
// SPDX-License-Identifier: MIT
#include "app.h"
#include "lang.h"

#include <stdio.h>

typedef void (*pattern_fn)(int scr);

static void pat_fill(int scr, uint16_t c)
{
    ui_clear(scr, c);
}

static void pat_red(int scr)
{
    pat_fill(scr, RGB15C(255, 0, 0));
}

static void pat_green(int scr)
{
    pat_fill(scr, RGB15C(0, 255, 0));
}

static void pat_blue(int scr)
{
    pat_fill(scr, RGB15C(0, 0, 255));
}

static void pat_white(int scr)
{
    pat_fill(scr, C_WHITE);
}

static void pat_black(int scr)
{
    pat_fill(scr, C_BLACK);
}

static void pat_gray(int scr)
{
    pat_fill(scr, RGB15C(128, 128, 128));
}

static void pat_bars(int scr)
{
    static const uint16_t c[8] = {
        RGB15C(255, 255, 255), RGB15C(255, 255, 0), RGB15C(0, 255, 255), RGB15C(0, 255, 0),
        RGB15C(255, 0, 255),   RGB15C(255, 0, 0),   RGB15C(0, 0, 255),   RGB15C(0, 0, 0),
    };
    for (int i = 0; i < 8; i++)
        ui_rect(scr, i * 32, 0, 32, SCR_H, c[i]);
}

static void pat_gradient(int scr)
{
    // 32 steps per channel: a missing step means a dead colour bit/line
    for (int x = 0; x < SCR_W; x++)
    {
        int v = x * 32 / SCR_W;
        uint16_t gray = (uint16_t)(v | (v << 5) | (v << 10) | 0x8000);
        ui_vline(scr, x, 0, 48, gray);
        ui_vline(scr, x, 48, 48, (uint16_t)(v | 0x8000));
        ui_vline(scr, x, 96, 48, (uint16_t)((v << 5) | 0x8000));
        ui_vline(scr, x, 144, 48, (uint16_t)((v << 10) | 0x8000));
    }
}

static void pat_checker(int scr)
{
    uint16_t *fb = ui_fb(scr);
    for (int y = 0; y < SCR_H; y++)
        for (int x = 0; x < SCR_W; x++)
            fb[y * SCR_W + x] = ((x ^ y) & 1) ? C_WHITE : C_BLACK;
    ui_mark(scr);
}

static void pat_border(int scr)
{
    ui_clear(scr, C_BLACK);
    ui_frame(scr, 0, 0, SCR_W, SCR_H, C_WHITE);
    ui_frame(scr, 2, 2, SCR_W - 4, SCR_H - 4, RGB15C(255, 0, 0));
    for (int x = 16; x < SCR_W; x += 16)
        ui_vline(scr, x, 4, SCR_H - 8, RGB15C(64, 64, 64));
    for (int y = 16; y < SCR_H; y += 16)
        ui_hline(scr, 4, y, SCR_W - 8, RGB15C(64, 64, 64));
    ui_line(scr, 0, 0, SCR_W - 1, SCR_H - 1, C_ACC);
    ui_line(scr, SCR_W - 1, 0, 0, SCR_H - 1, C_ACC);
}

static const struct
{
    const char *name;
    const char *look;
    pattern_fn fn;
} k_patterns[] = {
    { "Red", "Look for dark or bright dots.", pat_red },
    { "Green", "Look for dark or bright dots.", pat_green },
    { "Blue", "Look for dark or bright dots.", pat_blue },
    { "White", "Dark dots = dead pixels. Check for yellow tint or dim corners.", pat_white },
    { "Black", "Bright dots = stuck pixels. Look for light bleed.", pat_black },
    { "Gray", "Should be even. Blotches or bands mean pressure damage.", pat_gray },
    { "Colour bars", "Eight clean bars: white, yellow, cyan, green, magenta, red, blue, black.", pat_bars },
    { "Gradients", "Four smooth ramps. Missing steps or bands = a bad colour line.", pat_gradient },
    { "Checkerboard", "Fine pattern. Flicker or crawling lines mean a cable or LCD fault.", pat_checker },
    { "Edges & grid", "The white border must touch every edge. Lines should be straight.", pat_border },
};
#define NPAT ((int)DM_ARRAY_LEN(k_patterns))

static bool show_patterns(void)
{
    int i = 0;
    bool redraw = true;
    uint32_t shown_at = 0;
    bool label = true;
    for (;;)
    {
        if (redraw)
        {
            k_patterns[i].fn(SCR_TOP);
            k_patterns[i].fn(SCR_BOT);
            if (label)
            {
                char b[48], look[2][64];
                int nl = ui_wrap(k_patterns[i].look, 38, look, 2);
                int y = 161 - nl * 11;
                ui_round_rect(SCR_BOT, 8, y, 240, 184 - y, C_PANEL);
                phrase(b, sizeof(b), "%d/%d  %s", i + 1, NPAT, k_patterns[i].name);
                ui_text(SCR_BOT, &font_bold, 14, y + 2, C_ACC_L, b);
                for (int k = 0; k < nl; k++)
                    ui_text(SCR_BOT, &font_small, 14, y + 18 + k * 11, C_TEXT, look[k]);
            }
            plat_snapshot(k_patterns[i].name);
            redraw = false;
            shown_at = plat_frames();
        }
        plat_frame();
        const plat_input *in = plat_in();
        // the label hides after 3 s so the whole screen can be inspected
        if (label && plat_frames() - shown_at > 180)
        {
            label = false;
            redraw = true;
        }
        if ((in->down & (K_A | K_RIGHT | K_TOUCH)))
        {
            if (++i >= NPAT)
                return true;
            label = true;
            redraw = true;
        }
        if ((in->down & K_LEFT) && i > 0)
        {
            i--;
            label = true;
            redraw = true;
        }
        if (in->down & K_Y)
        {
            label = !label;
            redraw = true;
        }
        if (in->down & K_B)
            return false;
    }
}

static void big_number(int scr, const char *title, int n, const char *sub)
{
    ui_clear(scr, C_BG);
    ui_text_center(scr, &font_bold, SCR_W / 2, 60, C_ACC_L, title);
    char b[8];
    snprintf(b, sizeof(b), "%d", n);
    ui_text_center(scr, &font_big, SCR_W / 2, 84, C_WHITE, b);
    ui_text_center(scr, &font_small, SCR_W / 2, 120, C_DIM, sub);
}

static bool backlight_test(bool *responded, int *levels_tested)
{
    int orig = plat_backlight_get();
    int levels[6];
    int nl = 0;
    const char *what;
    if (A.hw.dsi_mode)
    {
        for (int l = 1; l <= 5; l++)
            levels[nl++] = l;
        what = "5 brightness levels";
    }
    else if (orig >= 2 && orig <= 5 && A.con.model != DM_MODEL_DS)
    {
        for (int l = 2; l <= 5; l++)
            levels[nl++] = l;
        what = "4 brightness levels";
    }
    else
    {
        levels[nl++] = 0;
        levels[nl++] = 5;
        what = "backlight off, then on";
    }
    char msg[200];
    phrase(msg, sizeof(msg),
           "The screens will step through %s, about one second each.\n\nWatch whether the brightness changes "
           "every time.",
           what);
    if (!ask_yes_no("Backlight test", msg, "Start", "Skip"))
        return false;
    for (int i = 0; i < nl; i++)
    {
        big_number(SCR_TOP, "Backlight level", levels[i], levels[i] == 0 ? "(off)" : "");
        big_number(SCR_BOT, "Backlight level", levels[i], levels[i] == 0 ? "(off)" : "");
        plat_snapshot("backlight");
        plat_frame();
        plat_backlight(levels[i]);
        for (int f = 0; f < (levels[i] == 0 ? 60 : 75); f++)
            plat_frame();
    }
    plat_backlight(orig > 0 ? orig : 5);
    *levels_tested = nl;
    *responded = ask_yes_no("Backlight test", "Did the brightness change at every step, evenly on both screens?",
                            "Yes", "No");
    return true;
}

static void display_run(void)
{
    msg_box("Display test",
            "Both screens will show test patterns.\n\nA or tap: next pattern\nLeft: previous\nY: hide/show the "
            "label\nB: stop\n\nLook closely for dead or stuck pixels, lines, stains and uneven colours.");
    wait_release();
    bool completed = show_patterns();
    wait_release();
    dm_section *s = sec_begin(SEC_DISPLAY);
    if (!completed)
    {
        sec_skip(s, "Pattern test stopped early");
        sec_unscored(s);
        sec_end(s);
        return;
    }
    sec_head(s, "Panels");
    bool pixels = ask_yes_no("Display test", "Did you see any dead (dark) or stuck (bright) pixels on either screen?",
                             "Yes", "No");
    if (pixels)
    {
        bool many = ask_yes_no("Display test", "More than 3 bad pixels, or a cluster of them?", "Yes", "No");
        if (many)
            sec_warn(s, 20, "Several dead/stuck pixels reported");
        else
            sec_warn(s, 8, "A few dead/stuck pixels reported");
        sec_note(s, "Dead pixels cannot be repaired, only by replacing the screen. Stuck pixels sometimes recover: "
                    "try the Stuck Pixel Fixer in Repair Mode.");
    }
    else
        sec_pass(s, "No dead or stuck pixels reported");
    A.pixels_reported = pixels;
    bool faults = ask_yes_no("Display test",
                             "Did any pattern show lines, wrong or missing colours, flicker or a shifted image?",
                             "Yes", "No");
    if (faults)
    {
        sec_fail(s, 35, "Lines, colour or flicker fault reported");
        sec_note(s, "This is usually a loose, dirty or damaged screen ribbon cable. Reseating it often helps.");
    }
    else
        sec_pass(s, "Colours, gradients and fine detail look correct");
    bool stains = ask_yes_no("Display test", "Any stains, dark patches, uneven light or yellow tint?", "Yes", "No");
    if (stains)
    {
        sec_warn(s, 10, "Stains or uneven backlight reported");
        sec_note(s, "Pressure marks or a worn backlight/diffuser layer.");
    }
    else
        sec_pass(s, "Even backlight, no stains reported");
    sec_head(s, "Backlight");
    bool ok = false;
    int nl = 0;
    if (backlight_test(&ok, &nl))
    {
        if (ok)
            sec_pass(s, nl == 2 ? "Backlight responds to both settings" : "Backlight responds to all %d settings", nl);
        else
        {
            sec_warn(s, 15, "Backlight did not respond to every setting");
            sec_note(s, "A dim or dead backlight can be a failing LED or a loose screen cable.");
        }
    }
    else
        sec_skip(s, "Backlight test skipped");
    sec_end(s);
}

static void rerun_display(int idx)
{
    (void)idx;
    display_run();
}

void test_display(void)
{
    display_run();
    view_section(&A.sec[SEC_DISPLAY], rerun_display);
}
