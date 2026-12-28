// DS Medic - RAM / VRAM tests.
//
// Data bus, address bus and own address are the three steps of Michael Barr's
// "Software-Based Memory Testing" (July 2000,
// https://barrgroup.com/embedded-systems/how-to/memory-test-suite-c): a single
// bit through the data lines, offsets that are powers of two for the address
// lines, then every word twice, the second time inverted. The random numbers
// are George Marsaglia's "Xorshift RNGs" (https://doi.org/10.18637/jss.v008.i14)
// with his shifts of 13, 17 and 5.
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

static bool step(mt *m, dm_progress_fn cb, void *ctx, int done, int total)
{
    if (!cb)
        return true;
    char what[40];
    phrase(what, sizeof(what), "Test: %s", m->test);
    if (!cb(ctx, done * 100 / total, what))
    {
        m->r->cancelled = true;
        return false;
    }
    return true;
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
        for (uint32_t i = 0; i < m->words; i++)
            W(m, i, pats[p]);
        for (uint32_t i = 0; i < m->words; i++)
            check(m, i, pats[p]);
        if (m->r->errors > 1000)
            break;
    }
}

// Every word holds its own address, and then the same with all bits turned.
static void own_address(mt *m)
{
    static const uint32_t turn[] = { 0, 0xFFFFFFFFu };
    for (int t = 0; t < 2; t++)
    {
        for (uint32_t i = 0; i < m->words; i++)
            W(m, i, (uint32_t)(uintptr_t)(m->base + i) ^ turn[t]);
        for (uint32_t i = 0; i < m->words; i++)
            check(m, i, (uint32_t)(uintptr_t)(m->base + i) ^ turn[t]);
    }
}

static inline uint32_t next_random(uint32_t x)
{
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    return x;
}

static void random_numbers(mt *m)
{
    const uint32_t seed = 0x1234567u;
    uint32_t x = seed;
    for (uint32_t i = 0; i < m->words; i++)
    {
        x = next_random(x);
        W(m, i, x);
    }
    x = seed;
    for (uint32_t i = 0; i < m->words; i++)
    {
        x = next_random(x);
        check(m, i, x);
    }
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
    void (*run)(mt *m);
} k_tests[] = {
    { DM_MT_DATABUS, "data bus", data_bus },
    { DM_MT_ADDRBUS, "address bus", address_bus },
    { DM_MT_PATTERNS, N_("patterns"), patterns },
    { DM_MT_ADDRESS, "own address", own_address },
    { DM_MT_RANDOM, N_("random"), random_numbers },
    { DM_MT_BYTES, "byte lanes", byte_lanes },
};

bool dm_memtest_run(volatile uint32_t *base, uint32_t bytes, int tests, const dm_mem_ops *ops, dm_progress_fn cb,
                    void *ctx, dm_memtest_result *r)
{
    memset(r, 0, sizeof(*r));
    mt m = { base, bytes / 4, ops, r, "" };
    r->bytes = m.words * 4;
    if (m.words < 16)
        return false;
    if (ops)
        tests &= ~DM_MT_BYTES; // they only know words
    int total = 0;
    for (size_t i = 0; i < DM_ARRAY_LEN(k_tests); i++)
        total += (tests & k_tests[i].bit) != 0;

    const uint64_t t0 = dm_time_us();
    bool go = true;
    for (size_t i = 0; i < DM_ARRAY_LEN(k_tests) && go; i++)
        if (tests & k_tests[i].bit)
        {
            m.test = k_tests[i].name;
            k_tests[i].run(&m);
            r->tests_run++;
            go = step(&m, cb, ctx, r->tests_run, total);
        }
    r->ms = (uint32_t)((dm_time_us() - t0) / 1000);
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
        sec_pass(s, "%s: %s OK (%d tests, %lu ms)", region, a, r->tests_run, (unsigned long)r->ms);
        return;
    }
    sec_fail(s, "%s: %lu {2?error|errors} in %s", region, (unsigned long)r->errors, a);
    sec_note(s, "First at %08lX (%s): wrote %08lX read %08lX", (unsigned long)r->first_bad, r->failed_test,
             (unsigned long)r->expected, (unsigned long)r->got);
    if (r->stuck_high || r->stuck_low)
        sec_note(s, "Bits flipped to 1: %08lX, to 0: %08lX", (unsigned long)r->stuck_high, (unsigned long)r->stuck_low);
    sec_note(s, "Faulty RAM causes random crashes and glitches.");
}
