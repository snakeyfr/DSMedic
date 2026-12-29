// DS Medic - only in the simulator: which text stands where on the screens.
// Finds texts that are drawn over each other or cut off, for the tests.
// SPDX-License-Identifier: MIT
#ifdef DM_SIM
#include "plat.h"
#include "ui_parts.h"

#include <stdio.h>
#include <string.h>

// Which text drew each pixel, 0: none.
#define TEXTS 4096
static uint16_t g_owner[2][SCR_W * SCR_H];
static struct
{
    int16_t x, y;
    char s[64];
} g_text[TEXTS];
static uint16_t g_now;
static const char *g_words;
static int g_over; // pixels of the text being drawn that stand on another one's

void ui_area_filled(int scr, int x, int y, int w, int h)
{
    for (int j = y; j < y + h; j++)
        memset(&g_owner[scr & 1][j * SCR_W + x], 0, (size_t)w * sizeof(uint16_t));
    if (w == SCR_W && h == SCR_H)
        plat_screen_cleared(scr & 1);
    else
        plat_area_filled(scr & 1, x, y, w, h);
}

void ui_text_begins(int scr, int x, int y, const char *s)
{
    g_now = (uint16_t)(g_now % (TEXTS - 1) + 1);
    g_text[g_now].x = (int16_t)x;
    g_text[g_now].y = (int16_t)y;
    snprintf(g_text[g_now].s, sizeof(g_text[0].s), "%s", s);
    g_words = s;
    g_over = 0;
}

void ui_text_pixel(int scr, int x, int y)
{
    uint16_t *o = &g_owner[scr & 1][y * SCR_W + x], t = g_now;
    if (*o && *o != t &&
        (g_text[*o].x != g_text[t].x || g_text[*o].y != g_text[t].y || strcmp(g_text[*o].s, g_text[t].s)))
        g_over++;
    *o = t;
}

void ui_text_ends(int scr, bool cut_off)
{
    const int x = g_text[g_now].x, y = g_text[g_now].y;
    if (cut_off)
        plat_text_issue("clipped", scr, x, y, g_words);
    if (g_over)
        plat_text_issue("overlap", scr, x, y, g_words);
    // Not a line of a list that is scrolled away. One that is half away counts from where it can be seen.
    if (y < ui_clip_box.y1 && y + 6 > ui_clip_box.y0)
        plat_text_drawn(scr & 1, x, DM_MAX(y, ui_clip_box.y0), g_words, -1);
}
#endif
