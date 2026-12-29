// DS Medic - unit tests: the memory test, on memory with made-up faults.
// SPDX-License-Identifier: MIT
#include <stdlib.h>

#include "memtest.h"
#include "tt.h"

typedef struct
{
    uint32_t stuck_mask;  // bits stuck at 1 at one address
    uint32_t stuck_index;
    uint32_t alias_bit;   // address line shorted: index ^ alias_bit hits the same cell
    uint32_t victim;      // this word gets a wrong bit whenever the one after it (or before it) is written; 0: none
    int neighbour;
    uint32_t leaky;       // this word loses its bits while the test waits; 0: none
    volatile uint32_t *base;
} fault;

static void f_wr(void *ctx, volatile uint32_t *p, uint32_t v)
{
    fault *f = (fault *)ctx;
    uint32_t i = (uint32_t)(p - f->base);
    if (f->alias_bit)
        i &= ~f->alias_bit;
    f->base[i] = v;
    if (f->victim && i == f->victim + (uint32_t)f->neighbour)
        f->base[f->victim] ^= 1;
}

static uint32_t f_rd(void *ctx, volatile uint32_t *p)
{
    fault *f = (fault *)ctx;
    uint32_t i = (uint32_t)(p - f->base);
    if (f->alias_bit)
        i &= ~f->alias_bit;
    uint32_t v = f->base[i];
    if (f->stuck_mask && i == f->stuck_index)
        v |= f->stuck_mask;
    return v;
}

#define WORDS (64 * 1024)
static uint32_t *g_buf;

static dm_memtest_result run(fault f, int tests)
{
    dm_memtest_result r;
    f.base = g_buf;
    const dm_mem_ops ops = { f_wr, f_rd, &f };
    CHECK(dm_memtest_run(g_buf, WORDS * 4, tests, &ops, NULL, NULL, &r));
    return r;
}

static void test_memtest(void)
{
    dm_memtest_result r;
    g_buf = malloc(WORDS * 4);
    CHECK(dm_memtest_run(g_buf, WORDS * 4, DM_MT_ALL, NULL, NULL, NULL, &r));
    CHECK_EQ(r.errors, 0);
    CHECK_EQ(r.tests_run, 7);
    dm_section s;
    sec_init(&s, "mem", "Memory");
    dm_memtest_report(&r, &s, "Main RAM");
    sec_finish(&s);
    CHECK_EQ(tt_find(&s, "Main RAM: 256.0 KB OK"), ST_PASS);
    sec_free(&s);

    r = run((fault){ .stuck_mask = 0x00010000, .stuck_index = 777 }, DM_MT_ALL);
    CHECK(r.errors > 0);
    CHECK_EQ(r.stuck_high, 0x00010000);
    CHECK_EQ(r.first_bad, (uintptr_t)(g_buf + 777));
    sec_init(&s, "mem", "Memory");
    dm_memtest_report(&r, &s, "Main RAM");
    sec_finish(&s);
    CHECK_EQ(s.status, ST_FAIL);
    CHECK(tt_find(&s, "Bits flipped to 1: 00010000") >= 0);
    sec_free(&s);

    r = run((fault){ .alias_bit = 1u << 12 }, DM_MT_ADDRBUS);
    CHECK(r.errors > 0);
    CHECK_STR(r.failed_test, "address bus");
    free(g_buf);
}

// Cells that disturb each other: plain patterns do not see them, the marching does.
static void test_marching(void)
{
    g_buf = malloc(WORDS * 4);
    for (int neighbour = -1; neighbour <= 1; neighbour += 2)
    {
        const dm_memtest_result r = run((fault){ .victim = 500, .neighbour = neighbour }, DM_MT_MARCH);
        CHECK(r.errors > 0);
        CHECK_STR(r.failed_test, "marching");
        CHECK_EQ(r.first_bad, (uintptr_t)(g_buf + 500));
    }
    CHECK_EQ(run((fault){ 0 }, DM_MT_MARCH).errors, 0);
    free(g_buf);
}

static bool time_passes(void *ctx, int pct, const char *what)
{
    fault *f = ctx;
    CHECK(pct >= 0 && pct <= 100 && what[0]);
    if (f->leaky)
        f->base[f->leaky] = 0;
    return true;
}

static bool stop_at_once(void *ctx, int pct, const char *what)
{
    (void)ctx, (void)pct, (void)what;
    return false;
}

static void test_keeping(void)
{
    g_buf = malloc(WORDS * 4);
    dm_memtest_result r;
    fault f = { .base = g_buf };
    CHECK(dm_memtest_run(g_buf, WORDS * 4, DM_MT_PATTERNS, NULL, NULL, NULL, &r));
    CHECK(dm_memtest_keep(g_buf, WORDS * 4, 5, NULL, time_passes, &f, &r));
    CHECK_EQ(r.errors, 0);
    CHECK_EQ(r.tests_run, 2);
    f.leaky = 1234;
    CHECK(dm_memtest_keep(g_buf, WORDS * 4, 5, NULL, time_passes, &f, &r));
    CHECK_EQ(r.errors, 1);
    CHECK_EQ(r.stuck_low, 0xFFFFFFFFu);
    CHECK_STR(r.failed_test, "keeping");
    CHECK(!dm_memtest_keep(g_buf, WORDS * 4, 5, NULL, stop_at_once, NULL, &r));
    CHECK(r.cancelled);
    free(g_buf);
}

const tt_case memtest_tests[] = {
    TT_CASE(test_memtest), TT_CASE(test_marching), TT_CASE(test_keeping), { NULL, NULL },
};
