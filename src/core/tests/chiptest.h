// DS Medic - Chip Test: questions with known answers for the units inside the
// main chip, and whether the answers are right.
//
// How the units work is in GBATEK (https://problemkaputt.de/gbatek.htm):
// "DS Maths", "DS 3D Tests", "DS 3D Matrix Load/Multiply", "DS Video Capture"
// and "DS Display Dimensions / Timings". The hardware side is in
// src/plat/ds/chips.c.
// SPDX-License-Identifier: MIT
#ifndef DM_CHIPTEST_H
#define DM_CHIPTEST_H

#include "dm_common.h"
#include "hwinfo.h"
#include "report.h"

// ---- sums: the unit that divides and takes square roots ----------------------------

typedef struct
{
    int64_t number, by;
} dm_division;
typedef struct
{
    int64_t quotient, rest;
    bool by_zero;
} dm_quotient;
#define DM_SUMS 400
// The awkward ones come first, then random numbers of every length.
dm_division dm_division_ask(int i);
bool dm_division_right(dm_division d, const dm_quotient *q);
uint64_t dm_root_ask(int i);
bool dm_root_right(uint64_t x, uint32_t root);

// ---- 3D: matrices ---------------------------------------------------------------------

// Numbers with 12 bits after the point, as the 3D unit takes them. They are all quarters: so the answers are exact, and
// nothing is rounded.
typedef struct
{
    int32_t projection[16], position[16];
    int16_t point[3];
} dm_matrices;
typedef struct
{
    int32_t clip[16];     // position times projection
    int32_t restored[16]; // the same once more, with the position back from the matrix stack
    int32_t point[4];     // the point (x, y, z, 1) times that
    bool inside, outside; // what the box test says about a box in the middle of the view, and about one far away
} dm_matrix_answer;
#define DM_MATRICES 32
dm_matrices dm_matrices_ask(int i);
bool dm_matrices_right(const dm_matrices *m, const dm_matrix_answer *a);

// ---- 3D: a picture --------------------------------------------------------------------

typedef struct
{
    int16_t x0, y0, x1, y1, z; // 12 bits after the point: x and y from -1 (left, bottom) to 1, z -1 is the nearest
    uint16_t color;
} dm_quad;
#define DM_QUADS 772
// 768 small squares, and 4 big ones behind them that are drawn last and must stay hidden.
void dm_3d_scene(dm_quad quads[DM_QUADS]);
// The dots in the middle of every square. The ones at the edges are not looked at.
#define DM_3D_DOTS (768 * 16)
int dm_3d_wrong_dots(const uint16_t *picture);

// ---- the results -------------------------------------------------------------------------

typedef enum
{
    DM_UNIT_LINK,       // the other processor
    DM_UNIT_DIVIDER,
    DM_UNIT_ROOTS,
    DM_UNIT_DMA,
    DM_UNIT_TIMERS,
    DM_UNIT_INTERRUPTS,
    DM_UNIT_MATRICES,
    DM_UNIT_3D,
    DM_UNIT_2D,
    DM_UNITS
} dm_unit;

typedef struct
{
    uint32_t asked, right; // asked 0: it could not be tried
} dm_answers;

typedef struct
{
    dm_answers unit[DM_UNITS];
    uint32_t frame_ns; // how long a frame takes on average, 0: not measured
} dm_chip_results;

// 263 lines of 355 dots, 6 cycles each, at 33.513982 MHz
#define DM_FRAME_NS 16715114u
bool dm_frame_right(uint32_t ns);

int dm_chip_errors(const dm_chip_results *r); // units with a wrong answer
void dm_chip_report(const dm_chip_results *r, dm_section *s);
// The other chips on the board: whether each of them answered at the start.
void dm_board_report(const dm_hwinfo *hw, dm_section *s);

#endif // DM_CHIPTEST_H
