// DS Medic - Chip Test: the questions, and what the right answers are
// (chiptest.h).
// SPDX-License-Identifier: MIT
#include "chiptest.h"
#include "lang.h"

#include <stdio.h>

// ---------------------------------------------------------------------------
// sums

// A random number of up to 64 bits, the same one for the same i. Short ones are as likely as long ones.
static uint64_t some_number(uint32_t i)
{
    uint32_t a = i * 2654435761u | 1, b;
    for (int k = 0; k < 4; k++)
        a = dm_next_random(a);
    b = dm_next_random(a);
    const uint32_t shift = dm_next_random(b) >> 26;
    return ((uint64_t)a << 32 | b) >> shift;
}

dm_division dm_division_ask(int i)
{
    static const dm_division k_awkward[] = {
        { 100, 7 },          { -100, 7 },          { 100, -7 },         { -100, -7 },
        { 1, 1 },            { 0, 5 },             { 6, 7 },            { INT64_MAX, 1 },
        { INT64_MIN, 1 },    { INT64_MIN + 1, -1 }, { INT64_MAX, INT64_MAX }, { INT64_MIN, INT64_MIN },
        { 1, INT64_MIN },    { INT64_MAX, 2 },     { INT64_MIN, 2 },    { 5, 0 },
        { -5, 0 },           { INT64_MIN, -1 },
    };
    if (i < (int)DM_ARRAY_LEN(k_awkward))
        return k_awkward[i];
    dm_division d = { (int64_t)some_number((uint32_t)i * 2), (int64_t)some_number((uint32_t)i * 2 + 1) };
    if (!d.by)
        d.by = 1;
    return d;
}

bool dm_division_right(dm_division d, const dm_quotient *q)
{
    if (!d.by) // it says so, and gives 1 with the opposite sign
        return q->by_zero && q->rest == d.number && q->quotient == (d.number < 0 ? 1 : -1);
    if (q->by_zero)
        return false;
    if (d.number == INT64_MIN && d.by == -1) // one too big for 64 bits
        return q->quotient == INT64_MIN && !q->rest;
    return q->quotient == d.number / d.by && q->rest == d.number % d.by;
}

uint64_t dm_root_ask(int i)
{
    static const uint64_t k_awkward[] = { 0, 1, 2, 3, 4, 15, 16, 17, UINT32_MAX, 1ull << 32, UINT64_MAX,
                                          0xFFFFFFFE00000001ull, 0xFFFFFFFE00000000ull };
    return i < (int)DM_ARRAY_LEN(k_awkward) ? k_awkward[i] : some_number((uint32_t)i + 10000);
}

bool dm_root_right(uint64_t x, uint32_t root)
{
    if ((uint64_t)root * root > x)
        return false;
    const uint64_t next = (uint64_t)root + 1;
    return root == UINT32_MAX || next * next > x;
}

// ---------------------------------------------------------------------------
// matrices

#define QUARTER 1024 // with 12 bits after the point

dm_matrices dm_matrices_ask(int i)
{
    dm_matrices m;
    uint32_t x = (uint32_t)i * 7919 + 1;
    for (int k = 0; k < 16; k++)
    {
        x = dm_next_random(x);
        m.projection[k] = ((int32_t)(x >> 8 & 31) - 16) * QUARTER;
        m.position[k] = ((int32_t)(x >> 16 & 31) - 16) * QUARTER;
    }
    for (int k = 0; k < 3; k++)
    {
        x = dm_next_random(x);
        m.point[k] = (int16_t)(((int)(x >> 8) % 63 - 31) * QUARTER);
    }
    return m;
}

bool dm_matrices_right(const dm_matrices *m, const dm_matrix_answer *a)
{
    int64_t clip[16];
    for (int r = 0; r < 4; r++)
        for (int c = 0; c < 4; c++)
        {
            int64_t sum = 0;
            for (int k = 0; k < 4; k++)
                sum += (int64_t)m->position[r * 4 + k] * m->projection[k * 4 + c];
            clip[r * 4 + c] = sum / 4096;
        }
    bool ok = a->inside && !a->outside;
    for (int k = 0; k < 16; k++)
        ok = ok && a->clip[k] == clip[k] && a->restored[k] == clip[k];
    for (int c = 0; c < 4; c++)
    {
        int64_t sum = clip[12 + c] * 4096;
        for (int k = 0; k < 3; k++)
            sum += m->point[k] * clip[k * 4 + c];
        ok = ok && a->point[c] == sum / 4096;
    }
    return ok;
}

// ---------------------------------------------------------------------------
// the 3D picture: 32 by 24 squares of 8 by 8 dots

#define COLS 32
#define ROWS 24

static uint16_t square_color(int col, int row)
{
    uint32_t x = (uint32_t)(row * COLS + col) * 2654435761u | 1;
    x = dm_next_random(dm_next_random(x));
    return (uint16_t)(x >> 9 & 0x7FFF);
}

void dm_3d_scene(dm_quad q[DM_QUADS])
{
    for (int row = 0; row < ROWS; row++)
        for (int col = 0; col < COLS; col++)
            *q++ = (dm_quad){ (int16_t)(col * 256 - 4096),       (int16_t)(4096 - row * 8192 / ROWS),
                              (int16_t)(col * 256 + 256 - 4096), (int16_t)(4096 - (row + 1) * 8192 / ROWS),
                              -2048, square_color(col, row) };
    for (int i = 0; i < 4; i++)
        *q++ = (dm_quad){ -4096, 4096, 4096, -4096, (int16_t)(i * 512 + 512), 0x7FFF };
}

int dm_3d_wrong_dots(const uint16_t *picture)
{
    int wrong = 0;
    for (int row = 0; row < ROWS; row++)
        for (int col = 0; col < COLS; col++)
            for (int dot = 0; dot < 16; dot++)
            {
                const int x = col * 8 + 2 + dot % 4, y = row * 8 + 2 + dot / 4;
                wrong += (picture[y * 256 + x] & 0x7FFF) != square_color(col, row);
            }
    return wrong;
}

// ---------------------------------------------------------------------------
// the report

bool dm_frame_right(uint32_t ns)
{
    return ns > DM_FRAME_NS - DM_FRAME_NS / 1000 && ns < DM_FRAME_NS + DM_FRAME_NS / 1000;
}

int dm_chip_errors(const dm_chip_results *r)
{
    int n = r->frame_ns && !dm_frame_right(r->frame_ns);
    for (int i = 0; i < DM_UNITS; i++)
        n += r->unit[i].right < r->unit[i].asked;
    return n;
}

static const struct
{
    const char *name, *right;
} k_units[DM_UNITS] = {
    [DM_UNIT_LINK] = { "Second processor", "%lu of %lu answers" },
    [DM_UNIT_DIVIDER] = { "Divisions", "%lu of %lu right" },
    [DM_UNIT_ROOTS] = { "Square roots", "%lu of %lu right" },
    [DM_UNIT_DMA] = { "Copying (DMA)", "%lu of %lu channels" },
    [DM_UNIT_TIMERS] = { "Timers", "%lu of %lu speeds" },
    [DM_UNIT_INTERRUPTS] = { "Interrupts", "%lu of %lu arrived" },
    [DM_UNIT_MATRICES] = { "3D sums", "%lu of %lu right" },
    [DM_UNIT_3D] = { "3D picture", "%lu of %lu dots right" },
    [DM_UNIT_2D] = { "Screen picture", "%lu of %lu dots right" },
};

void dm_chip_report(const dm_chip_results *r, dm_section *s)
{
    sec_head(s, "Inside the main chip");
    for (int i = 0; i < DM_UNITS; i++)
    {
        const unsigned long asked = r->unit[i].asked, right = r->unit[i].right;
        if (!asked)
            sec_kv(s, ST_SKIP, k_units[i].name, "not possible right now");
        else
            sec_kv(s, right == asked ? ST_PASS : ST_WARN, k_units[i].name, k_units[i].right, right, asked);
    }
    if (r->frame_ns)
    {
        const uint32_t hz100 = (uint32_t)(100000000000ull / r->frame_ns);
        sec_kv(s, dm_frame_right(r->frame_ns) ? ST_PASS : ST_WARN, "Pictures per second", "%lu.%02lu",
               (unsigned long)(hz100 / 100), (unsigned long)(hz100 % 100));
    }
    const int errors = dm_chip_errors(r);
    if (!errors)
        return;
    phrase(s->summary, sizeof(s->summary), "%d unexpected {1?answer|answers}", errors);
    sec_note(s, "Run the test again. If the same line comes back, games may crash or show wrong pictures.");
    sec_note(s, "This test is new in 2.0 and was only tried in an emulator. Please tell us about a wrong alarm: More > "
                "Feedback.");
}

void dm_board_report(const dm_hwinfo *hw, dm_section *s)
{
    const dm_arm7_info *a = &hw->a7;
    const struct
    {
        const char *name;
        bool here, answers;
    } chips[] = {
        { "Firmware chip", true, a->fw_ok },
        { "Clock chip", true, a->rtc_ok },
        { "Power chip", true, a->pm_ok },
        { "Wi-Fi chip", true, a->wifi_id != 0 && a->wifi_id != 0xFFFF },
        // In DS mode it is only known to answer when it tells its temperature. A DSi's never does there ("DS
        // Touch Screen Controller" in GBATEK), and its silence says nothing.
        { "Touch and sound chip", hw->dsi_mode || a->tsc_ok, hw->dsi_mode ? a->cdc_ok : a->tsc_ok },
        { "Power controller", hw->dsi_mode, a->bptwl_ok },
        { "NAND", hw->dsi_mode, a->cid_ok || a->cid_parsed_ok || hw->nand_ok },
    };
    sec_head(s, "Chips on the board");
    for (size_t i = 0; i < DM_ARRAY_LEN(chips); i++)
        if (chips[i].here)
            sec_kv(s, chips[i].answers ? ST_PASS : ST_WARN, chips[i].name, chips[i].answers ? "answers" : "no answer");
}
