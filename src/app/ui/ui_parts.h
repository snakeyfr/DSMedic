// DS Medic - what the files of the drawing layer share among themselves.
// SPDX-License-Identifier: MIT
#ifndef DM_UI_PARTS_H
#define DM_UI_PARTS_H

#include "ui.h"

typedef struct
{
    int16_t x0, y0, x1, y1; // x1 and y1 are outside
} ui_box;
extern ui_box ui_clip_box; // what may be drawn on

// Draws the pixels of a letter or an icon in colour c. px: 4 bits each, the left one in the low half.
void ui_draw_shape(int scr, int x, int y, int w, int h, const uint8_t *px, uint16_t c);

// The simulator keeps account of which text stands where (sim_text.c): texts that are cut off, or drawn over each
// other, are found by the tests. On the console these do nothing.
#ifdef DM_SIM
void ui_area_filled(int scr, int x, int y, int w, int h);
void ui_text_begins(int scr, int x, int y, const char *s);
void ui_text_pixel(int scr, int x, int y);
void ui_text_ends(int scr, bool cut_off);
#else
static inline void ui_area_filled(int scr, int x, int y, int w, int h)
{
}
static inline void ui_text_begins(int scr, int x, int y, const char *s)
{
}
static inline void ui_text_pixel(int scr, int x, int y)
{
}
static inline void ui_text_ends(int scr, bool cut_off)
{
}
#endif

#endif
