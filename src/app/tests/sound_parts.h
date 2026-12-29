// DS Medic - what the screens of the sound tests have in common.
// SPDX-License-Identifier: MIT
#ifndef DM_SOUND_PARTS_H
#define DM_SOUND_PARTS_H

#include "app.h"

enum
{
    PAN_LEFT = 0,
    PAN_BOTH = 64,
    PAN_RIGHT = 127
};

// A new step of a sound test: its name and what to do on the top screen, and an empty bottom screen with "Stop".
void sound_screen(const char *test, const char *step, const char *what, const char *hint);
bool sound_stopped(void); // B, or a tap on "Stop"
// Both speakers, with waves coming out of the one that plays. pan < 0: none does.
void speakers_draw(int pan, int frame);

#endif // DM_SOUND_PARTS_H
