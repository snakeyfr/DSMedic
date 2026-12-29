// DS Medic - pictures that fill both screens, for the display test and the
// Screen Lab, and the screen that goes through them.
// SPDX-License-Identifier: MIT
#ifndef DM_TEST_PICTURES_H
#define DM_TEST_PICTURES_H

#include "app.h"

typedef struct
{
    const char *name;
    const char *look;        // what to look for
    void (*draw)(int scr);
    void (*move)(int frame); // for a picture that moves: draws what changes, on both screens. NULL: it stands still
} test_picture;

// Shows them one after the other. A or a tap: the next one, LEFT: the one before, Y: the label, B: stop. True when the
// user has seen the last one.
bool pictures_show(const test_picture *list, int n);

void picture_red(int scr);
void picture_green(int scr);
void picture_blue(int scr);
void picture_white(int scr);
void picture_black(int scr);
void picture_gray(int scr);
void picture_bars(int scr);
void picture_ramps(int scr);        // white, red, green and blue in their 32 steps
void picture_checkerboard(int scr); // single dots
void picture_edges(int scr);        // a frame at the very edge, and a grid

// A gray level from 0 to 31 as a colour
static inline uint16_t gray15(int v)
{
    return (uint16_t)(v | v << 5 | v << 10 | 0x8000);
}

#endif // DM_TEST_PICTURES_H
