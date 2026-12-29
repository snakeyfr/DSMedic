// DS Medic - the text of a message or a question. One that is longer than its
// place can be scrolled with the D-pad or the stylus: the English texts are
// written to fit, but a translation or a long file name may need more room.
// SPDX-License-Identifier: MIT
#include "app.h"
#include "lang.h"

#define LEFT 14
#define WIDTH (SCR_W - 2 * LEFT)
#define LINES_MAX 40

static struct
{
    char lines[LINES_MAX][UI_LINE];
    int n, room;      // how many lines there are, and how many are seen at once
    int first;        // the first one that is seen
    int y, h;
    bool grabbed;     // the stylus moves the text
    int grab_y, grab_first;
} T;

static void lines_draw(void)
{
    const ui_font *f = &font_small;
    ui_rect(SCR_BOT, LEFT, T.y, SCR_W - LEFT - 7, T.h, C_PANEL);
    for (int i = 0; i < T.room; i++)
        ui_text_raw(SCR_BOT, f, LEFT, T.y + i * f->step, C_TEXT, T.lines[T.first + i]);
    const int bar = T.h * T.room / T.n;
    ui_round(SCR_BOT, SCR_W - 11, T.y + (T.h - bar) * T.first / (T.n - T.room), 3, bar, 1, C_ACC);
}

void longtext_draw(int y, int h, const char *text)
{
    T.n = ui_wrap_clip(&font_small, text, WIDTH, T.lines, LINES_MAX);
    T.room = (h - font_small.h) / font_small.step + 1;
    T.y = y;
    T.h = h;
    T.first = 0;
    T.grabbed = false;
    if (T.n <= T.room)
    {
        ui_text_box(SCR_BOT, LEFT, y, WIDTH, h, C_TEXT, text);
        return;
    }
#ifdef DM_SIM
    if (dm_lang_now() == DM_LANG_EN)
        plat_text_issue("longer than its card", SCR_BOT, LEFT, y, text);
#endif
    lines_draw();
}

void longtext_input(void)
{
    if (T.n <= T.room)
        return;
    const plat_input *in = plat_in();
    int first = T.first;
    if (in->repeat & K_DOWN)
        first++;
    if (in->repeat & K_UP)
        first--;
    if (in->down & K_TOUCH)
    {
        T.grabbed = in->py >= T.y && in->py < T.y + T.h;
        T.grab_y = in->py;
        T.grab_first = first;
    }
    T.grabbed &= in->touching;
    if (T.grabbed)
        first = T.grab_first + (T.grab_y - in->py) / font_small.step;
    first = DM_CLAMP(first, 0, T.n - T.room);
    if (first == T.first)
        return;
    T.first = first;
    lines_draw();
}
