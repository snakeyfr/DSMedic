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

bool dm_memtest_run(volatile uint32_t *base, uint32_t bytes, int tests, const dm_mem_ops *ops, dm_progress_fn cb,
                    void *ctx, dm_memtest_result *r)
{
    memset(r, 0, sizeof(*r));
    mt m = { base, bytes / 4, ops, r, "" };
    r->bytes = m.words * 4;
    if (m.words < 16)
        return false;
    uint64_t t0 = dm_time_us();
    int total = 0, done = 0;
    for (int b = 1; b <= DM_MT_BYTES; b <<= 1)
        total += (tests & b) ? 1 : 0;

    if (tests & DM_MT_DATABUS)
    {
        m.test = "data bus";
        for (uint32_t bit = 1; bit; bit <<= 1)
        {
            W(&m, 0, bit);
            check(&m, 0, bit);
            W(&m, 0, ~bit);
            check(&m, 0, ~bit);
        }
        r->tests_run++;
        if (!step(&m, cb, ctx, ++done, total))
            goto out;
    }
    if (tests & DM_MT_ADDRBUS)
    {
        // Write a marker at every power-of-two offset and make sure writing
        // one location does not alias another (shorted/open address lines).
        m.test = "address bus";
        const uint32_t pat = 0xAAAAAAAAu, anti = 0x55555555u;
        for (uint32_t off = 1; off < m.words; off <<= 1)
            W(&m, off, pat);
        W(&m, 0, anti);
        for (uint32_t off = 1; off < m.words; off <<= 1)
            check(&m, off, pat);
        W(&m, 0, pat);
        for (uint32_t t = 1; t < m.words; t <<= 1)
        {
            W(&m, t, anti);
            check(&m, 0, pat);
            for (uint32_t off = 1; off < m.words; off <<= 1)
                if (off != t)
                    check(&m, off, pat);
            W(&m, t, pat);
        }
        r->tests_run++;
        if (!step(&m, cb, ctx, ++done, total))
            goto out;
    }
    if (tests & DM_MT_PATTERNS)
    {
        static const uint32_t pats[] = { 0x00000000u, 0xFFFFFFFFu, 0x55555555u, 0xAAAAAAAAu, 0x0F0F0F0Fu, 0xF0F0F0F0u };
        m.test = N_("patterns");
        for (size_t p = 0; p < DM_ARRAY_LEN(pats); p++)
        {
            for (uint32_t i = 0; i < m.words; i++)
                W(&m, i, pats[p]);
            for (uint32_t i = 0; i < m.words; i++)
                check(&m, i, pats[p]);
            if (r->errors > 1000)
                break;
        }
        r->tests_run++;
        if (!step(&m, cb, ctx, ++done, total))
            goto out;
    }
    if (tests & DM_MT_ADDRESS)
    {
        m.test = "own address";
        for (uint32_t i = 0; i < m.words; i++)
            W(&m, i, (uint32_t)(uintptr_t)(base + i));
        for (uint32_t i = 0; i < m.words; i++)
            check(&m, i, (uint32_t)(uintptr_t)(base + i));
        for (uint32_t i = 0; i < m.words; i++)
            W(&m, i, ~(uint32_t)(uintptr_t)(base + i));
        for (uint32_t i = 0; i < m.words; i++)
            check(&m, i, ~(uint32_t)(uintptr_t)(base + i));
        r->tests_run++;
        if (!step(&m, cb, ctx, ++done, total))
            goto out;
    }
    if (tests & DM_MT_RANDOM)
    {
        m.test = N_("random");
        uint32_t x = 0x1234567u;
        for (uint32_t i = 0; i < m.words; i++)
        {
            x ^= x << 13;
            x ^= x >> 17;
            x ^= x << 5;
            W(&m, i, x);
        }
        x = 0x1234567u;
        for (uint32_t i = 0; i < m.words; i++)
        {
            x ^= x << 13;
            x ^= x >> 17;
            x ^= x << 5;
            check(&m, i, x);
        }
        r->tests_run++;
        if (!step(&m, cb, ctx, ++done, total))
            goto out;
    }
    if ((tests & DM_MT_BYTES) && !ops)
    {
        // Byte and halfword lanes (main RAM only; VRAM ignores byte writes)
        m.test = "byte lanes";
        uint32_t n = DM_MIN(m.words, 4096u);
        volatile uint8_t *b8 = (volatile uint8_t *)base;
        volatile uint16_t *b16 = (volatile uint16_t *)base;
        for (uint32_t i = 0; i < n * 4; i++)
            b8[i] = (uint8_t)(i * 7 + 1);
        for (uint32_t i = 0; i < n; i++)
        {
            uint32_t e = (uint32_t)(uint8_t)(i * 28 + 1) | ((uint32_t)(uint8_t)(i * 28 + 8) << 8) |
                         ((uint32_t)(uint8_t)(i * 28 + 15) << 16) | ((uint32_t)(uint8_t)(i * 28 + 22) << 24);
            check(&m, i, e);
        }
        for (uint32_t i = 0; i < n * 2; i++)
            b16[i] = (uint16_t)(i * 0x0101u + 0x8001u);
        for (uint32_t i = 0; i < n; i++)
        {
            uint32_t lo = (uint16_t)(2 * i * 0x0101u + 0x8001u), hi = (uint16_t)((2 * i + 1) * 0x0101u + 0x8001u);
            check(&m, i, lo | (hi << 16));
        }
        r->tests_run++;
        step(&m, cb, ctx, ++done, total);
    }
out:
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
