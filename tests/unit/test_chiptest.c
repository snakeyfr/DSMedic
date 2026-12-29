// DS Medic - unit tests: the Chip Test's questions, and whether it knows right
// answers from wrong ones.
// SPDX-License-Identifier: MIT
#include <stdlib.h>

#include "chiptest.h"
#include "tt.h"

static void test_divisions(void)
{
    int by_zero = 0, negative = 0;
    for (int i = 0; i < DM_SUMS; i++)
    {
        const dm_division d = dm_division_ask(i);
        dm_quotient q = { 0 };
        if (!d.by)
            q = (dm_quotient){ d.number < 0 ? 1 : -1, d.number, true };
        else if (d.number == INT64_MIN && d.by == -1)
            q = (dm_quotient){ INT64_MIN, 0, false };
        else
            q = (dm_quotient){ d.number / d.by, d.number % d.by, false };
        CHECK(dm_division_right(d, &q));
        q.rest ^= 1;
        CHECK(!dm_division_right(d, &q));
        q.rest ^= 1;
        const int64_t right = q.quotient;
        q.quotient = (int64_t)((uint64_t)right ^ 1ull << (i % 64));
        CHECK(!dm_division_right(d, &q));
        q.quotient = right;
        q.by_zero = !q.by_zero;
        CHECK(!dm_division_right(d, &q));
        by_zero += !d.by;
        negative += d.number < 0;
    }
    CHECK_EQ(by_zero, 2);
    CHECK(negative > 5);
}

static uint32_t root_of(uint64_t x)
{
    uint64_t r = 0;
    for (int bit = 31; bit >= 0; bit--)
        if ((r | 1ull << bit) * (r | 1ull << bit) <= x)
            r |= 1ull << bit;
    return (uint32_t)r;
}

static void test_roots(void)
{
    for (int i = 0; i < DM_SUMS; i++)
    {
        const uint64_t x = dm_root_ask(i);
        const uint32_t r = root_of(x);
        CHECK(dm_root_right(x, r));
        CHECK(!dm_root_right(x, r + 1));
        CHECK(r == 0 || !dm_root_right(x, r - 1));
    }
}

static dm_matrix_answer worked_out(const dm_matrices *m)
{
    dm_matrix_answer a = { .inside = true };
    for (int i = 0; i < 16; i++)
    {
        int64_t sum = 0;
        for (int k = 0; k < 4; k++)
            sum += (int64_t)m->position[i / 4 * 4 + k] * m->projection[k * 4 + i % 4];
        CHECK_EQ(sum % 4096, 0); // nothing is rounded
        a.clip[i] = a.restored[i] = (int32_t)(sum / 4096);
        CHECK_EQ(a.clip[i], sum / 4096);
    }
    for (int c = 0; c < 4; c++)
    {
        int64_t sum = (int64_t)a.clip[12 + c] * 4096;
        for (int k = 0; k < 3; k++)
            sum += (int64_t)m->point[k] * a.clip[k * 4 + c];
        CHECK_EQ(sum % 4096, 0);
        a.point[c] = (int32_t)(sum / 4096);
        CHECK_EQ(a.point[c], sum / 4096);
    }
    return a;
}

static void test_matrices(void)
{
    for (int i = 0; i < DM_MATRICES; i++)
    {
        const dm_matrices m = dm_matrices_ask(i);
        dm_matrix_answer a = worked_out(&m);
        CHECK(dm_matrices_right(&m, &a));
        a.clip[i % 16]++;
        CHECK(!dm_matrices_right(&m, &a));
        a.clip[i % 16]--;
        a.restored[i % 16]--;
        CHECK(!dm_matrices_right(&m, &a));
        a.restored[i % 16]++;
        a.point[i % 4] ^= 1;
        CHECK(!dm_matrices_right(&m, &a));
        a.point[i % 4] ^= 1;
        a.outside = true;
        CHECK(!dm_matrices_right(&m, &a));
    }
}

static void test_3d_picture(void)
{
    dm_quad *q = malloc(sizeof(dm_quad) * DM_QUADS);
    uint16_t *picture = malloc(256 * 192 * 2);
    dm_3d_scene(q);
    for (int i = 0; i < 768; i++)
    {
        CHECK(q[i].z < q[768].z); // the small ones are in front
        for (int y = i / 32 * 8; y < i / 32 * 8 + 8; y++)
            for (int x = i % 32 * 8; x < i % 32 * 8 + 8; x++)
                picture[y * 256 + x] = q[i].color | 0x8000;
    }
    CHECK_EQ(dm_3d_wrong_dots(picture), 0);
    picture[4 * 256 + 4] ^= 1;
    CHECK_EQ(dm_3d_wrong_dots(picture), 1);
    memset(picture, 0xFF, 256 * 192 * 2);
    CHECK(dm_3d_wrong_dots(picture) > DM_3D_DOTS * 9 / 10);
    free(picture);
    free(q);
}

static void test_chip_report(void)
{
    dm_chip_results r = { .frame_ns = DM_FRAME_NS };
    for (int i = 0; i < DM_UNITS; i++)
        r.unit[i] = (dm_answers){ 50, 50 };
    CHECK_EQ(dm_chip_errors(&r), 0);
    dm_section s;
    sec_init(&s, "chips", "Chip Test");
    dm_chip_report(&r, &s);
    sec_finish(&s);
    CHECK_EQ(s.status, ST_PASS);
    CHECK_EQ(tt_find(&s, "Divisions: 50 of 50 right"), ST_PASS);
    CHECK_EQ(tt_find(&s, "Pictures per second: 59.82"), ST_PASS);
    sec_free(&s);

    r.unit[DM_UNIT_DMA].right = 49;
    r.unit[DM_UNIT_TIMERS] = (dm_answers){ 0, 0 }; // they were in use
    r.frame_ns = DM_FRAME_NS + DM_FRAME_NS / 500;
    CHECK_EQ(dm_chip_errors(&r), 2);
    sec_init(&s, "chips", "Chip Test");
    dm_chip_report(&r, &s);
    sec_finish(&s);
    CHECK_EQ(s.status, ST_WARN); // only tried in an emulator: it is never called broken
    CHECK_EQ(s.n_fail, 0);
    CHECK_STR(s.summary, "2 unexpected answers");
    CHECK_EQ(tt_find(&s, "Copying (DMA): 49 of 50 channels"), ST_WARN);
    CHECK_EQ(tt_find(&s, "Timers: not possible right now"), ST_SKIP);
    sec_free(&s);
}

static void test_board_report(void)
{
    dm_hwinfo hw = { .dsi_mode = false };
    hw.a7.fw_ok = hw.a7.rtc_ok = hw.a7.pm_ok = 1;
    hw.a7.wifi_id = 0xC340;
    dm_section s;
    sec_init(&s, "chips", "Chip Test");
    dm_board_report(&hw, &s);
    sec_finish(&s);
    CHECK_EQ(s.status, ST_PASS);
    CHECK_EQ(tt_find(&s, "Wi-Fi chip: answers"), ST_PASS);
    CHECK(tt_find(&s, "Touch and sound chip") < 0); // a DSi's says nothing in DS mode, and that is no fault
    CHECK(tt_find(&s, "NAND") < 0);
    sec_free(&s);

    hw.dsi_mode = true;
    hw.a7.bptwl_ok = 1;
    hw.nand_ok = true;
    sec_init(&s, "chips", "Chip Test");
    dm_board_report(&hw, &s);
    sec_finish(&s);
    CHECK_EQ(tt_find(&s, "Touch and sound chip: no answer"), ST_WARN);
    CHECK_EQ(tt_find(&s, "Power controller: answers"), ST_PASS);
    CHECK_EQ(tt_find(&s, "NAND: answers"), ST_PASS);
    sec_free(&s);
}

const tt_case chiptest_tests[] = {
    TT_CASE(test_divisions),   TT_CASE(test_roots),        TT_CASE(test_matrices), TT_CASE(test_3d_picture),
    TT_CASE(test_chip_report), TT_CASE(test_board_report), { NULL, NULL },
};
