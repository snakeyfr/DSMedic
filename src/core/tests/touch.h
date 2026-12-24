// DS Medic - what the touch screen tests measured, and what it means.
// SPDX-License-Identifier: MIT
#ifndef DM_TOUCH_H
#define DM_TOUCH_H

#include "dm_common.h"
#include "firmware.h"
#include "report.h"

typedef struct
{
    int16_t x, y; // pixels
} dm_tpoint;

// --- accuracy: nine targets to touch ---------------------------------------
#define DM_TOUCH_TARGETS 9
// DS Medic's own limit. 10 pixels are about 2.4 mm (256 pixels are 62 mm on a
// DS Lite), more than a hand with a stylus misses a target by.
#define DM_TOUCH_OFF_PX 10

typedef struct
{
    int n;
    int16_t tx[DM_TOUCH_TARGETS], ty[DM_TOUCH_TARGETS]; // target centres
    int32_t mx[DM_TOUCH_TARGETS], my[DM_TOUCH_TARGETS]; // where the touches landed, x16
    bool done[DM_TOUCH_TARGETS];
} dm_touch_targets;

void dm_touch_targets_init(dm_touch_targets *t);
// Target i was touched: n readings, of which the average counts.
void dm_touch_targets_set(dm_touch_targets *t, int i, const dm_tpoint *pts, int n);

typedef struct
{
    int measured;
    int mean_err10, max_err10; // pixels x10
    int worst;                 // target with the largest error, -1 none
} dm_touch_acc;

void dm_touch_accuracy(const dm_touch_targets *t, dm_touch_acc *a);

// --- steadiness: the stylus held still ---------------------------------------
// DS Medic's own limit, standard deviation in pixels x100: 2 pixels are about
// half a millimetre.
#define DM_TOUCH_WANDER 200

typedef struct
{
    int n;
    int sd_x100, sd_y100; // standard deviation in pixels x100
    int range_x, range_y; // largest minus smallest reading, pixels
    int dropouts;         // times the touch was lost while held
} dm_touch_jitter;

void dm_touch_jitter_eval(const dm_tpoint *pts, int n, int dropouts, dm_touch_jitter *j);

// --- coverage: the whole screen painted, in squares of 16 x 16 pixels -----------
#define DM_GRID_W 16
#define DM_GRID_H 12

typedef struct
{
    uint8_t hit[DM_GRID_H][DM_GRID_W];
} dm_touch_grid;

void dm_touch_grid_add(dm_touch_grid *g, int x, int y);
int dm_touch_grid_count(const dm_touch_grid *g);
// Squares that never answered although those all around them did. Empty ones
// that reach the edge of the screen are left out: "It may be impossible to
// press locations close to the screen borders" (GBATEK, "DS Touch Screen
// Controller"), and nobody may have painted there.
int dm_touch_grid_dead(const dm_touch_grid *g);

// --- all of it -------------------------------------------------------------------
typedef struct
{
    bool have_acc, have_jitter, have_grid;
    dm_touch_acc acc;
    dm_touch_jitter jit;
    dm_touch_grid grid;
} dm_touch_results;

// us: the stored calibration, NULL when it could not be read.
void dm_touch_report(const dm_touch_results *t, const dm_user_settings *us, dm_section *s);

#endif // DM_TOUCH_H
