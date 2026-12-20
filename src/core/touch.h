// DS Medic - touch screen (digitizer) analysis.
// SPDX-License-Identifier: MIT
#ifndef DM_TOUCH_H
#define DM_TOUCH_H

#include "dm_common.h"
#include "firmware.h"
#include "report.h"

typedef struct
{
    int16_t x, y;       // pixels
    uint16_t rawx, rawy;
    uint16_t z1, z2;
} dm_tpoint;

// --- accuracy: tap targets -------------------------------------------------
#define DM_TOUCH_TARGETS 9
typedef struct
{
    int n;
    int16_t tx[DM_TOUCH_TARGETS], ty[DM_TOUCH_TARGETS];   // target centres
    int32_t mx[DM_TOUCH_TARGETS], my[DM_TOUCH_TARGETS];   // measured (x16 fixed point)
    uint32_t rawx[DM_TOUCH_TARGETS], rawy[DM_TOUCH_TARGETS];
    bool done[DM_TOUCH_TARGETS];
} dm_touch_targets;

void dm_touch_targets_init(dm_touch_targets *t);
// Average a hold (n samples) on target i.
void dm_touch_targets_set(dm_touch_targets *t, int i, const dm_tpoint *pts, int n);

typedef struct
{
    int measured;
    int mean_err10, max_err10; // pixels x10
    int worst;
    // Linear fit raw->pixel (per axis) from the measured targets
    bool fit_ok;
    int32_t scale_x1000, scale_y1000; // ADC per pixel x1000
    int32_t off_x, off_y;             // raw value at pixel 0
    int cal_err10;                    // firmware calibration vs fit, px x10
} dm_touch_acc;

void dm_touch_accuracy(const dm_touch_targets *t, const dm_user_settings *us, dm_touch_acc *a);

// --- jitter: steady hold ----------------------------------------------------
typedef struct
{
    int n;
    int sd_x100, sd_y100;     // standard deviation in pixels x100
    int range_x, range_y;     // max-min pixels
    int dropouts;             // samples lost while held
} dm_touch_jitter;

void dm_touch_jitter_eval(const dm_tpoint *pts, int n, int dropouts, dm_touch_jitter *j);

// --- linearity: drag along a guide line ---------------------------------------
typedef struct
{
    int n;
    int rms_dev100;  // RMS distance from the best-fit line, px x100
    int max_dev;     // px
    int max_gap;     // largest jump between consecutive samples, px
    int length;      // covered length, px
    bool horizontal;
} dm_touch_line;

void dm_touch_line_eval(const dm_tpoint *pts, int n, bool horizontal, dm_touch_line *l);

// --- coverage grid: paint the whole screen ---------------------------------
#define DM_GRID_W 16
#define DM_GRID_H 12
typedef struct
{
    uint8_t hit[DM_GRID_H][DM_GRID_W];
} dm_touch_grid;

void dm_touch_grid_add(dm_touch_grid *g, int x, int y);
int dm_touch_grid_count(const dm_touch_grid *g);
// Dead cells surrounded by touched cells (likely dead zones).
int dm_touch_grid_dead(const dm_touch_grid *g);

// --- pressure (DS-mode TSC only) ---------------------------------------------
typedef struct
{
    int n;
    int z1_min, z1_max, z2_min, z2_max;
    bool responsive; // values change with pressure
} dm_touch_pressure;

void dm_touch_pressure_eval(const dm_tpoint *pts, int n, dm_touch_pressure *p);

// Combined report.
typedef struct
{
    bool have_acc, have_jitter, have_hline, have_vline, have_grid, have_pressure;
    dm_touch_acc acc;
    dm_touch_jitter jit;
    dm_touch_line hline, vline;
    dm_touch_grid grid;
    dm_touch_pressure pres;
    int edge_hits; // corners/edges reached (0..4)
} dm_touch_results;

void dm_touch_report(const dm_touch_results *t, const dm_user_settings *us, dm_section *s);

#endif // DM_TOUCH_H
