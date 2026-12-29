// DS Medic - RAM / VRAM tests.
//
// Data bus, address bus and own address are the three steps of Michael Barr's
// "Software-Based Memory Testing" (July 2000,
// https://barrgroup.com/embedded-systems/how-to/memory-test-suite-c): a single
// bit through the data lines, offsets that are powers of two for the address
// lines, then every word twice, the second time inverted.
//
// "Marching" is March C-, the usual test for cells that disturb each other (A.
// J. van de Goor, "Using March Tests to Test SRAMs", IEEE Design & Test of
// Computers, March 1993, https://doi.org/10.1109/54.199799). dm_memtest_keep()
// is the bit fade test of MemTest86, with a much shorter wait
// (https://www.memtest86.com/tech_individual-test-descr.html).
// SPDX-License-Identifier: MIT
#include "memtest.h"
#include "lang.h"

#include <stdio.h>

typedef struct
{
    volatile uint32_t *base;
    uint32_t words;
    const dm_mem_ops *ops;
    dm_memtest_result *r;
    const char *test;
    dm_progress_fn cb;
    void *ctx;
    int done, total; // passes over the whole memory
} mt;

static inline void W(mt *m, uint32_t i, uint32_t v)
{
    if (m->ops)
        m->ops->wr32(m->ops->ctx, m->base + i, v);
    else
        m->base[i] = v;
}

static inline uint32_t R(mt *m, uint32_t i)
{
    return m->ops ? m->ops->rd32(m->ops->ctx, m->base + i) : m->base[i];
}

static void bad(mt *m, uint32_t i, uint32_t exp, uint32_t got)
{
    dm_memtest_result *r = m->r;
    if (r->errors == 0)
    {
        r->first_bad = (uintptr_t)(m->base + i);
        r->expected = exp;
        r->got = got;
        dm_strlcpy(r->failed_test, m->test, sizeof(r->failed_test));
    }
    r->errors++;
    r->stuck_high |= got & ~exp;
    r->stuck_low |= exp & ~got;
}

static inline void check(mt *m, uint32_t i, uint32_t exp)
{
    uint32_t got = R(m, i);
    if (got != exp)
        bad(m, i, exp, got);
}

// Shows how far it is. false: the user stopped it.
static bool go_on(mt *m)
{
    char what[40];
    if (!m->cb || m->r->cancelled)
        return !m->r->cancelled;
    phrase(what, sizeof(what), "Test: %s", m->test);
    m->r->cancelled = !m->cb(m->ctx, m->done * 100 / m->total, what);
    return !m->r->cancelled;
}

// After each pass over the whole memory
static bool pass(mt *m)
{
    m->done++;
    return go_on(m);
}

static void fill(mt *m, uint32_t v)
{
    for (uint32_t i = 0; i < m->words; i++)
        W(m, i, v);
}

static void check_all(mt *m, uint32_t v)
{
    for (uint32_t i = 0; i < m->words; i++)
        check(m, i, v);
}

// A single bit through all of the data lines.
static void data_bus(mt *m)
{
    for (uint32_t bit = 1; bit; bit <<= 1)
    {
        W(m, 0, bit);
        check(m, 0, bit);
        W(m, 0, ~bit);
        check(m, 0, ~bit);
    }
}

// A marker at every offset that is a power of two: writing one place must not
// change another (address lines that are open or touch each other).
static void address_bus(mt *m)
{
    const uint32_t pat = 0xAAAAAAAAu, anti = 0x55555555u;
    for (uint32_t off = 1; off < m->words; off <<= 1)
        W(m, off, pat);
    W(m, 0, anti);
    for (uint32_t off = 1; off < m->words; off <<= 1)
        check(m, off, pat);
    W(m, 0, pat);
    for (uint32_t t = 1; t < m->words; t <<= 1)
    {
        W(m, t, anti);
        check(m, 0, pat);
        for (uint32_t off = 1; off < m->words; off <<= 1)
            if (off != t)
                check(m, off, pat);
        W(m, t, pat);
    }
}

static void patterns(mt *m)
{
    static const uint32_t pats[] = { 0x00000000u, 0xFFFFFFFFu, 0x55555555u, 0xAAAAAAAAu, 0x0F0F0F0Fu, 0xF0F0F0F0u };
    for (size_t p = 0; p < DM_ARRAY_LEN(pats); p++)
    {
        fill(m, pats[p]);
        if (!pass(m))
            return;
        check_all(m, pats[p]);
        if (!pass(m))
            return;
    }
}

// March C-: every word is turned over right after it was read, first upwards and then downwards. What is written into
// one cell must not change the ones that come later.
static void march(mt *m)
{
    fill(m, 0);
    if (!pass(m))
        return;
    for (int down = 0; down < 2; down++)
        for (int k = 0; k < 2; k++)
        {
            const uint32_t old = k ? 0xFFFFFFFFu : 0;
            for (uint32_t n = 0; n < m->words; n++)
            {
                const uint32_t i = down ? m->words - 1 - n : n;
                check(m, i, old);
                W(m, i, ~old);
            }
            if (!pass(m))
                return;
        }
    check_all(m, 0);
    pass(m);
}

// Every word holds its own address, and then the same with all bits turned.
static void own_address(mt *m)
{
    static const uint32_t turn[] = { 0, 0xFFFFFFFFu };
    for (int t = 0; t < 2; t++)
    {
        for (uint32_t i = 0; i < m->words; i++)
            W(m, i, (uint32_t)(uintptr_t)(m->base + i) ^ turn[t]);
        if (!pass(m))
            return;
        for (uint32_t i = 0; i < m->words; i++)
            check(m, i, (uint32_t)(uintptr_t)(m->base + i) ^ turn[t]);
        if (!pass(m))
            return;
    }
}

static void random_numbers(mt *m)
{
    const uint32_t seed = 0x1234567u;
    uint32_t x = seed;
    for (uint32_t i = 0; i < m->words; i++)
    {
        x = dm_next_random(x);
        W(m, i, x);
    }
    if (!pass(m))
        return;
    x = seed;
    for (uint32_t i = 0; i < m->words; i++)
    {
        x = dm_next_random(x);
        check(m, i, x);
    }
    pass(m);
}

// Writes of 8 and of 16 bits, read back as whole words.
static void byte_lanes(mt *m)
{
    const uint32_t n = DM_MIN(m->words, 4096u);
    volatile uint8_t *b8 = (volatile uint8_t *)m->base;
    volatile uint16_t *b16 = (volatile uint16_t *)m->base;
    for (uint32_t i = 0; i < n * 4; i++)
        b8[i] = (uint8_t)(i * 7 + 1);
    for (uint32_t i = 0; i < n; i++)
    {
        const uint32_t e = (uint32_t)(uint8_t)(i * 28 + 1) | ((uint32_t)(uint8_t)(i * 28 + 8) << 8) |
                           ((uint32_t)(uint8_t)(i * 28 + 15) << 16) | ((uint32_t)(uint8_t)(i * 28 + 22) << 24);
        check(m, i, e);
    }
    for (uint32_t i = 0; i < n * 2; i++)
        b16[i] = (uint16_t)(i * 0x0101u + 0x8001u);
    for (uint32_t i = 0; i < n; i++)
    {
        const uint32_t lo = (uint16_t)(2 * i * 0x0101u + 0x8001u), hi = (uint16_t)((2 * i + 1) * 0x0101u + 0x8001u);
        check(m, i, lo | (hi << 16));
    }
}

static const struct
{
    int bit; // DM_MT_...
    const char *name;
    int passes; // over the whole memory; 0: it only looks at some places
    void (*run)(mt *m);
} k_tests[] = {
    { DM_MT_DATABUS, "data bus", 0, data_bus },
    { DM_MT_ADDRBUS, "address bus", 0, address_bus },
    { DM_MT_PATTERNS, N_("patterns"), 12, patterns },
    { DM_MT_MARCH, N_("marching"), 6, march },
    { DM_MT_ADDRESS, "own address", 4, own_address },
    { DM_MT_RANDOM, N_("random"), 2, random_numbers },
    { DM_MT_BYTES, "byte lanes", 0, byte_lanes },
};

bool dm_memtest_run(volatile uint32_t *base, uint32_t bytes, int tests, const dm_mem_ops *ops, dm_progress_fn cb,
                    void *ctx, dm_memtest_result *r)
{
    memset(r, 0, sizeof(*r));
    mt m = { base, bytes / 4, ops, r, "", cb, ctx, 0, 1 };
    r->bytes = m.words * 4;
    if (m.words < 16)
        return false;
    if (ops)
        tests &= ~DM_MT_BYTES; // they only know words
    for (size_t i = 0; i < DM_ARRAY_LEN(k_tests); i++)
        if (tests & k_tests[i].bit)
            m.total += k_tests[i].passes;

    const uint64_t t0 = dm_time_us();
    for (size_t i = 0; i < DM_ARRAY_LEN(k_tests) && !r->cancelled; i++)
        if (tests & k_tests[i].bit)
        {
            m.test = k_tests[i].name;
            if (!go_on(&m))
                break;
            k_tests[i].run(&m);
            r->tests_run++;
        }
    r->ms = (uint32_t)((dm_time_us() - t0) / 1000);
    return !r->cancelled;
}

bool dm_memtest_keep(volatile uint32_t *base, uint32_t bytes, uint32_t wait_ms, const dm_mem_ops *ops,
                     dm_progress_fn cb, void *ctx, dm_memtest_result *r)
{
    mt m = { base, bytes / 4, ops, r, N_("keeping"), cb, ctx, 0, 100 };
    const uint64_t t0 = dm_time_us();
    for (int k = 0; k < 2 && go_on(&m); k++)
    {
        fill(&m, k ? 0 : 0xFFFFFFFFu);
        const uint64_t since = dm_time_us();
        for (uint64_t ms = 0; ms < wait_ms && go_on(&m); ms = (dm_time_us() - since) / 1000)
            m.done = (int)(k * 50 + ms * 50 / wait_ms);
        if (!r->cancelled)
            check_all(&m, k ? 0 : 0xFFFFFFFFu);
    }
    r->tests_run++;
    r->ms += (uint32_t)((dm_time_us() - t0) / 1000);
    return !r->cancelled;
}

void dm_memtest_report(const dm_memtest_result *r, dm_section *s, const char *region)
{
    char a[24];
    dm_fmt_size(a, sizeof(a), r->bytes);
    if (r->cancelled)
    {
        sec_skip(s, "%s test cancelled", region);
        return;
    }
    if (r->errors == 0)
    {
        sec_kv(s, ST_PASS, region, "%s OK", a);
        return;
    }
    sec_kv(s, ST_FAIL, region, "%lu {1?error|errors} in %s", (unsigned long)r->errors, a);
    sec_note(s, "First at %08lX (%s): wrote %08lX read %08lX", (unsigned long)r->first_bad, r->failed_test,
             (unsigned long)r->expected, (unsigned long)r->got);
    if (r->stuck_high || r->stuck_low)
        sec_note(s, "Bits flipped to 1: %08lX, to 0: %08lX", (unsigned long)r->stuck_high, (unsigned long)r->stuck_low);
    sec_note(s, "Faulty RAM causes random crashes and glitches.");
}
