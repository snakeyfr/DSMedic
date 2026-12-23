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
    volatile uint32_t *base;
} fault;

static void f_wr(void *ctx, volatile uint32_t *p, uint32_t v)
{
    fault *f = (fault *)ctx;
    uint32_t i = (uint32_t)(p - f->base);
    if (f->alias_bit)
        i &= ~f->alias_bit;
    f->base[i] = v;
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

static void test_memtest(void)
{
    uint32_t words = 64 * 1024;
    uint32_t *buf = (uint32_t *)malloc(words * 4);
    dm_memtest_result r;
    CHECK(dm_memtest_run(buf, words * 4, DM_MT_ALL, NULL, NULL, NULL, &r));
    CHECK_EQ(r.errors, 0);
    CHECK_EQ(r.tests_run, 6);

    fault f = { .stuck_mask = 0x00010000, .stuck_index = 777, .base = buf };
    dm_mem_ops ops = { f_wr, f_rd, &f };
    CHECK(dm_memtest_run(buf, words * 4, DM_MT_ALL, &ops, NULL, NULL, &r));
    CHECK(r.errors > 0);
    CHECK_EQ(r.stuck_high, 0x00010000);
    CHECK_EQ(r.first_bad, (uintptr_t)(buf + 777));
    dm_section s;
    sec_init(&s, "mem", "Memory", 10);
    dm_memtest_report(&r, &s, "Main RAM");
    sec_finish(&s);
    CHECK_EQ(s.status, ST_FAIL);
    CHECK(tt_find(&s, "Bits flipped to 1: 00010000") >= 0);
    sec_free(&s);

    fault g = { .alias_bit = 1u << 12, .base = buf };
    dm_mem_ops ops2 = { f_wr, f_rd, &g };
    CHECK(dm_memtest_run(buf, words * 4, DM_MT_ADDRBUS, &ops2, NULL, NULL, &r));
    CHECK(r.errors > 0);
    CHECK_STR(r.failed_test, "address bus");
    free(buf);
}

const tt_case memtest_tests[] = {
    TT_CASE(test_memtest), { NULL, NULL },
};
