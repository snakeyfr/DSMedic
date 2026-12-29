// DS Medic - the display test: colours, patterns and the backlight.
//
// Software cannot see the screens, so this test only shows pictures and asks.
// What the notes say about a fault comes from Nintendo's support pages
// (https://en-americas-support.nintendo.com/app/answers/detail/a_id/...):
//   4649 dots, 4643 lines, 4642 blotches
// SPDX-License-Identifier: MIT
#include "lang.h"
#include "test_pictures.h"

#include <stdio.h>

static const char k_title[] = "Display test";

static const test_picture k_patterns[] = {
    { .name = "Red", .look = "Look for dots in another colour.", .draw = picture_red },
    { .name = "Green", .look = "Look for dots in another colour.", .draw = picture_green },
    { .name = "Blue", .look = "Look for dots in another colour.", .draw = picture_blue },
    { .name = "White", .look = "Look for dark dots, stains and uneven light.", .draw = picture_white },
    { .name = "Black", .look = "Look for dots that are lit.", .draw = picture_black },
    { .name = "Gray", .look = "It should be even, without blotches or bands.", .draw = picture_gray },
    { .name = "Colour bars", .look = "Eight clean bars: white, yellow, cyan, green, magenta, red, blue, black.",
      .draw = picture_bars },
    { .name = "Gradients", .look = "Four ramps from dark to bright, 32 steps each, without gaps.",
      .draw = picture_ramps },
    { .name = "Checkerboard", .look = "Black and white dots in turn, without lines. LCDs may flicker a little here.",
      .draw = picture_checkerboard },
    { .name = "Edges & grid", .look = "The white frame must touch every edge, and the lines must be straight.",
      .draw = picture_edges },
};

// ---------------------------------------------------------------------------
// the backlight

typedef struct
{
    int level[6];
    int n;
    const char *what;
} light_steps;

// A DS Lite has four levels and a DSi has five. A first DS can only be switched on and off.
static light_steps steps_here(int now)
{
    light_steps s = { .what = "backlight off, then on" };
    const bool lite = !A.hw.dsi_mode && now >= 2 && now <= 5 && A.con.model != DM_MODEL_DS;
    if (A.hw.dsi_mode || lite)
    {
        for (int l = lite ? 2 : 1; l <= 5; l++)
            s.level[s.n++] = l;
        s.what = lite ? "4 brightness levels" : "5 brightness levels";
        return s;
    }
    s.level[s.n++] = 0;
    s.level[s.n++] = 5;
    return s;
}

static void level_draw(int scr, int level)
{
    char b[8];
    ui_page(scr);
    ui_card(scr, 48, 44, SCR_W - 96, 104);
    ui_text_center(scr, &font_bold, SCR_W / 2, 56, C_ACC_L, "Backlight level");
    snprintf(b, sizeof(b), "%d", level);
    ui_text_center(scr, &font_huge, SCR_W / 2, 76, C_TEXT, b);
    if (!level)
        ui_text_center(scr, &font_text, SCR_W / 2, 122, C_DIM, "(off)");
}

// Returns how many settings were shown, 0 when the user skips it. *ok: each of them could be seen.
static int backlight(bool *ok)
{
    const int before = plat_backlight_get();
    const light_steps s = steps_here(before);
    char msg[200];
    phrase(msg, sizeof(msg),
           "The screens will step through %s, about one second each.\n\nWatch whether the brightness changes "
           "every time.",
           s.what);
    if (!ask_yes_no("Backlight test", msg, "Start", "Skip"))
        return 0;
    for (int i = 0; i < s.n; i++)
    {
        level_draw(SCR_TOP, s.level[i]);
        level_draw(SCR_BOT, s.level[i]);
        plat_snapshot("backlight");
        plat_frame();
        plat_backlight(s.level[i]);
        for (int f = 0; f < (s.level[i] ? 75 : 60); f++)
            plat_frame();
    }
    plat_backlight(before > 0 ? before : 5);
    *ok = ask_yes_no("Backlight test", "Did the brightness change at every step, evenly on both screens?", "Yes", "No");
    return s.n;
}

// ---------------------------------------------------------------------------
// the questions

static void ask_dots(dm_section *s)
{
    const bool seen = ask_yes_no(k_title, "Did you see dots that stay dark, or lit in one colour, on either screen?",
                                 "Yes", "No");
    A.dots = seen ? DOTS_SEEN : DOTS_NONE;
    if (seen)
    {
        sec_warn(s, "Stuck or dark dots reported");
        sec_note(s, "One or two are common on LCD screens and do not get more, says Nintendo.");
    }
    else
        sec_pass(s, "No stuck or dark dots reported");
}

static void ask_faults(dm_section *s)
{
    if (ask_yes_no(k_title, "Did any pattern show lines, wrong or missing colours, flicker or a shifted image?", "Yes",
                   "No"))
    {
        sec_fail(s, "Lines, colour or flicker fault reported");
        sec_note(s, "Lines mean that a part of the screen is damaged, usually after a drop or a hit, says Nintendo.");
    }
    else
        sec_pass(s, "Colours, gradients and fine detail look correct");
}

static void ask_stains(dm_section *s)
{
    if (ask_yes_no(k_title, "Any stains, dark patches, uneven light or yellow tint?", "Yes", "No"))
    {
        sec_warn(s, "Stains or uneven backlight reported");
        sec_note(s, "Blotches that stay when the console is off mean that the screen is cracked, says Nintendo.");
    }
    else
        sec_pass(s, "Even backlight, no stains reported");
}

static void check_backlight(dm_section *s)
{
    bool ok = false;
    const int n = backlight(&ok);
    if (!n)
        sec_skip(s, "Backlight test skipped");
    else if (!ok)
        sec_warn(s, "Backlight did not respond to every setting");
    else if (n == 2)
        sec_pass(s, "Backlight responds to both settings");
    else
        sec_pass(s, "Backlight responds to all %d settings", n);
}

bool test_display(bool deep)
{
    (void)deep;
    msg_box(k_title,
            "Both screens will show test patterns.\n\nA or tap: next pattern\nLeft: previous\nY: hide/show the "
            "label\nB: stop\n\nLook closely for stuck or dark dots, lines, stains and uneven colours.");
    if (!pictures_show(k_patterns, DM_ARRAY_LEN(k_patterns)))
        return false;
    top_describe(k_title, ICO_EYE, "What you saw", "Only you can see the screens: your answers are the result.", -1);
    dm_section *s = sec_begin(SEC_DISPLAY);
    sec_head(s, "What you saw");
    ask_dots(s);
    ask_faults(s);
    ask_stains(s);
    sec_head(s, "Backlight");
    check_backlight(s);
    sec_end(s);
    return true;
}
