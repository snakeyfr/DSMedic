// DS Medic in the simulator - the units inside the main chip, for the Chip
// Test, worked out in plain C. With "--fault chip-<name>" one of them gives a
// wrong answer.
// SPDX-License-Identifier: MIT
#include "sim.h"

#include <string.h>

static dm_quotient divide(dm_division d)
{
    if (!d.by)
        return (dm_quotient){ d.number < 0 ? 1 : -1, d.number, true };
    if (d.number == INT64_MIN && d.by == -1)
        return (dm_quotient){ INT64_MIN, 0, false };
    return (dm_quotient){ d.number / d.by, d.number % d.by, false };
}

static uint32_t root(uint64_t x)
{
    uint32_t r = 0;
    for (uint32_t bit = 1u << 31; bit; bit >>= 1)
        if ((uint64_t)(r | bit) * (r | bit) <= x)
            r |= bit;
    return r;
}

static void multiply(const int32_t a[16], const int32_t b[16], int32_t out[16])
{
    for (int r = 0; r < 4; r++)
        for (int c = 0; c < 4; c++)
        {
            int64_t sum = 0;
            for (int k = 0; k < 4; k++)
                sum += (int64_t)a[r * 4 + k] * b[k * 4 + c];
            out[r * 4 + c] = (int32_t)(sum >> 12);
        }
}

static dm_matrix_answer ask_matrices(const dm_matrices *m)
{
    dm_matrix_answer a = { .inside = true, .outside = false };
    multiply(m->position, m->projection, a.clip);
    memcpy(a.restored, a.clip, sizeof(a.clip));
    for (int c = 0; c < 4; c++)
    {
        int64_t sum = (int64_t)a.clip[12 + c] * 4096;
        for (int k = 0; k < 3; k++)
            sum += (int64_t)m->point[k] * a.clip[k * 4 + c];
        a.point[c] = (int32_t)(sum >> 12);
    }
    return a;
}

// The 3D picture: squares, the nearer ones in front.
static void draw(uint16_t *picture)
{
    static dm_quad quads[DM_QUADS];
    static int16_t depth[256 * 192];
    dm_3d_scene(quads);
    for (int i = 0; i < 256 * 192; i++)
        depth[i] = INT16_MAX;
    for (int i = 0; i < DM_QUADS; i++)
    {
        const dm_quad *q = &quads[i];
        for (int y = 0; y < 192; y++)
            for (int x = 0; x < 256; x++)
            {
                const int px = (x * 2 + 1) * 4096 / 256 - 4096, py = 4096 - (y * 2 + 1) * 4096 / 192;
                if (px < q->x0 || px >= q->x1 || py > q->y0 || py <= q->y1 || q->z >= depth[y * 256 + x])
                    continue;
                depth[y * 256 + x] = q->z;
                picture[y * 256 + x] = q->color;
            }
    }
}

static uint32_t answers_right(dm_unit unit)
{
    uint32_t right = 0;
    if (unit == DM_UNIT_DIVIDER)
        for (int i = 0; i < DM_SUMS; i++)
        {
            const dm_quotient q = divide(dm_division_ask(i));
            right += dm_division_right(dm_division_ask(i), &q);
        }
    else if (unit == DM_UNIT_ROOTS)
        for (int i = 0; i < DM_SUMS; i++)
            right += dm_root_right(dm_root_ask(i), root(dm_root_ask(i)));
    else if (unit == DM_UNIT_MATRICES)
        for (int i = 0; i < DM_MATRICES; i++)
        {
            const dm_matrices m = dm_matrices_ask(i);
            const dm_matrix_answer a = ask_matrices(&m);
            right += dm_matrices_right(&m, &a);
        }
    else if (unit == DM_UNIT_3D)
    {
        static uint16_t picture[256 * 192];
        draw(picture);
        right = DM_3D_DOTS - (uint32_t)dm_3d_wrong_dots(picture);
    }
    return right;
}

dm_answers plat_chip_ask(dm_unit unit)
{
    static const struct
    {
        const char *fault;
        uint32_t asked;
        bool work; // worked out here; the others are always right
    } k_units[DM_UNITS] = {
        [DM_UNIT_LINK] = { "chip-link", 50, false },
        [DM_UNIT_DIVIDER] = { "chip-divider", DM_SUMS, true },
        [DM_UNIT_ROOTS] = { "chip-roots", DM_SUMS, true },
        [DM_UNIT_DMA] = { "chip-dma", 4, false },
        [DM_UNIT_TIMERS] = { "chip-timers", 4, false },
        [DM_UNIT_INTERRUPTS] = { "chip-interrupts", 50, false },
        [DM_UNIT_MATRICES] = { "chip-matrices", DM_MATRICES, true },
        [DM_UNIT_3D] = { "chip-3d", DM_3D_DOTS, true },
        [DM_UNIT_2D] = { "chip-2d", 256 * 192, false },
    };
    dm_answers a = { k_units[unit].asked, 0 };
    if (unit == DM_UNIT_DMA && prof_dsi_mode())
        a.asked = 8;
    a.right = k_units[unit].work ? answers_right(unit) : a.asked;
    if (plat_sim_fault(k_units[unit].fault))
        a.right--;
    sim_us += 50000;
    return a;
}

uint32_t plat_frame_ns(void)
{
    sim_us += 1000000; // it counts for a second
    return plat_sim_fault("chip-frames") ? DM_FRAME_NS + 40000 : DM_FRAME_NS;
}
