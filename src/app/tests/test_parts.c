// DS Medic - what the screens of several tests have in common.
// SPDX-License-Identifier: MIT
#include "test_parts.h"

#include <string.h>

void graph_add(test_graph *g, int pct)
{
    if (g->n == GRAPH_MAX)
        memmove(g->v, g->v + 1, --g->n);
    g->v[g->n++] = (uint8_t)DM_CLAMP(pct, 0, 100);
}

void graph_draw(int scr, int x, int y, int w, int h, const test_graph *g, uint16_t c)
{
    const int step = w / GRAPH_MAX;
    ui_rect(scr, x, y, w, h, C_PANEL2);
    for (int i = 1; i < 4; i++)
        ui_hline(scr, x, y + h * i / 4, w, ui_mix(C_PANEL2, C_LINE, 120));
    for (int i = 0; i < g->n; i++)
    {
        const int bar = DM_MAX(g->v[i] * h / 100, 1);
        ui_rect(scr, x + i * step, y + h - bar, step, bar, c);
    }
}

int value_row(int scr, int x, int y, int w, const char *name, const char *value)
{
    ui_text(scr, &font_text, x, y, C_DIM, name);
    ui_text_right(scr, &font_bold, x + w, y, C_TEXT, value);
    return y + font_text.step + 2;
}

void look_at_it(void)
{
    for (int f = 0; f < 600 && !plat_quit_requested(); f++)
    {
        plat_frame();
        if (plat_in()->down & (K_A | K_B | K_TOUCH))
            break;
    }
    wait_release();
}
