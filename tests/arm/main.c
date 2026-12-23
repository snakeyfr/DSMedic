// DS Medic - the unit tests on the DS's own processor.
//
// The same tests as on a PC (tests/unit), for the parts that need no disk
// images. They find what a PC cannot: here char is unsigned, long and
// pointers have 32 bits, and the compiler makes ARM code. Then this times
// the encryption of a report, and measures the stack it takes: the whole app
// has 16 KB.
//
// Results go to the no$gba debug port, which tests/emu/run_arm.py reads.
// SPDX-License-Identifier: MIT
#include <nds.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>

#include "hash.h"
#include "seal.h"
#include "tt.h"

#define SUITE(name) extern const tt_case name[];
#include "suites.inc"
#undef SUITE

static const struct
{
    const char *name;
    const tt_case *cases;
} suites[] = {
#define SUITE(name) { #name, name },
#include "suites.inc"
#undef SUITE
};

static void say(const char *fmt, ...)
{
    static char buf[256];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(buf, sizeof(buf), fmt, ap);
    va_end(ap);
    for (char *p = buf; *p; p++)
        if (*p == '%') // the port's own format character
            *p = '_';
    DC_FlushRange(buf, sizeof(buf));
    *(vu32 *)0x04FFFA18 = (uint32_t)buf;
}

// ---- time and stack ----------------------------------------------------------------------

#define STACK (24 * 1024)
#define PAINT 0xC5

typedef struct
{
    const char *what;
    size_t n;
    const uint8_t *key;
    const uint8_t *in;
    uint8_t *out;
    uint8_t open_key[32];
    uint32_t us;
    bool ok;
} job;

static int seal_job(void *arg)
{
    job *j = arg;
    static const uint8_t seed[32] = { 1, 2, 3 };
    cpuStartTiming(0);
    j->ok = dm_seal_request(j->key, seed, "upload", j->in, j->n, j->out, DM_SEAL_REQUEST_HEAD + 7 + j->n, j->open_key) > 0;
    j->us = (uint32_t)timerTicks2usec(cpuEndTiming());
    return 0;
}

static int open_job(void *arg)
{
    job *j = arg;
    char *text;
    size_t tl;
    cpuStartTiming(0);
    j->ok = dm_seal_open(j->key, j->out, DM_SEAL_ANSWER_HEAD + 4 + j->n, &text, &tl) == 200 && tl == j->n;
    j->us = (uint32_t)timerTicks2usec(cpuEndTiming());
    return 0;
}

static void measure(const char *what, cothread_entrypoint_t fn, job *j)
{
    uint8_t *stack = aligned_alloc(8, STACK);
    memset(stack, PAINT, STACK);
    cothread_t t = cothread_create_manual(fn, j, stack, STACK, 0);
    while (!cothread_has_joined(t))
        cothread_yield();
    cothread_delete(t);
    size_t left = 0;
    while (left < STACK && stack[left] == PAINT)
        left++;
    say("ARMTEST time %s: %lu us, %u bytes of stack, %s", what, (unsigned long)j->us, (unsigned)(STACK - left),
        j->ok ? "ok" : "FAILED");
    if (!j->ok)
        tt_failures++;
    free(stack);
}

// A NAND backup hashes 240 MB, twice.
static int sha1_job(void *arg)
{
    job *j = arg;
    cpuStartTiming(0);
    dm_sha1(j->in, j->n, j->out);
    j->us = (uint32_t)timerTicks2usec(cpuEndTiming());
    j->ok = true;
    return 0;
}

static void timing(void)
{
    static const uint8_t server[32] = { 7, 7, 7 };
    static uint8_t in[44 * 1024], out[45 * 1024], pub[32];
    memset(in, 'x', sizeof(in));
    dm_seal_public_key(server, pub);
    job j = { .key = pub, .in = in, .out = out };
    static const size_t sizes[] = { 64, 12 * 1024, 44 * 1024 };
    for (size_t i = 0; i < DM_ARRAY_LEN(sizes); i++)
    {
        char what[40];
        j.n = sizes[i];
        snprintf(what, sizeof(what), "seal %u bytes", (unsigned)j.n);
        measure(what, seal_job, &j);
    }
    static const uint8_t akey[32] = { 9 }, nonce[24] = { 4 };
    j.key = akey;
    j.n = 20 * 1024;
    dm_seal_answer(akey, nonce, 200, in, j.n, out, sizeof(out));
    measure("open 20480 bytes", open_job, &j);
    j.n = 32 * 1024;
    measure("SHA-1 of 32768 bytes", sha1_job, &j);
}

// ---- the tests ------------------------------------------------------------------------------

static int run_all(void *arg)
{
    (void)arg;
    int ncases = 0;
    for (size_t i = 0; i < DM_ARRAY_LEN(suites); i++)
    {
        int n = 0, before = tt_failures;
        for (const tt_case *c = suites[i].cases; c->name; c++, n++)
        {
            tt_current = c->name;
            c->fn();
        }
        say("ARMTEST %s: %d cases, %s", suites[i].name, n, tt_failures == before ? "ok" : "FAILED");
        ncases += n;
    }
    timing();
    say("ARMTEST total: %d cases, %d checks, %d failures", ncases, tt_checks, tt_failures);
    return 0;
}

int main(void)
{
    consoleDebugInit(DebugDevice_NOCASH); // what CHECK prints
    say("ARMTEST start");
    // on a stack of its own: the tests keep more there than the app does
    cothread_t t = cothread_create(run_all, NULL, 256 * 1024, 0);
    while (!cothread_has_joined(t))
        cothread_yield();
    say("DMSNAP:done");
    for (;;)
        swiWaitForVBlank();
}
