// DS Medic - the memory test: main RAM, video memory and the small fast
// memories. The patterns are in core/tests/memtest.c.
// SPDX-License-Identifier: MIT
#include "app.h"
#include "lang.h"

#include <stdlib.h>

#define RESERVE (512 * 1024) // main RAM that is left for DS Medic itself
#define KEEP_MS 10000        // how long the memory has to keep all ones, and then all zeros

// The biggest free piece of main RAM, or 1 MB of it.
static void *free_ram(bool all, uint32_t *bytes)
{
    const uint32_t free_b = plat_heap_free();
    uint32_t want = 1024 * 1024;
    if (all)
        want = free_b > RESERVE ? free_b - RESERVE : 0;
    want = DM_MIN(want, free_b) & ~0xFFFFu;
    void *ram = NULL;
    while (want >= 64 * 1024 && !(ram = aligned_alloc(32, want)))
        want -= 64 * 1024;
    *bytes = want;
    return ram;
}

static bool main_ram(bool all, memory_tell tell, void *ctx)
{
    uint32_t bytes;
    void *ram = free_ram(all, &bytes);
    if (!ram)
    {
        tell(ctx, "Main RAM", NULL);
        return true;
    }
    volatile uint32_t *p = plat_uncached(ram, bytes);
    dm_memtest_result r;
    bool ok = dm_memtest_run(p, bytes, DM_MT_ALL, NULL, work_progress_cb, NULL, &r);
    if (ok && all)
        ok = dm_memtest_keep(p, bytes, KEEP_MS, NULL, work_progress_cb, NULL, &r);
    if (ok)
        tell(ctx, "Main RAM", &r);
    free(ram);
    return ok;
}

// The others are small enough to be done between two pictures. Nothing is shown meanwhile: drawing needs a part of the
// stack that is being tested.
static bool other_memories(memory_tell tell, void *ctx)
{
    for (int i = 0; i < plat_memory_count(); i++)
    {
        char what[48];
        phrase(what, sizeof(what), "Testing %s...", plat_memory_name(i));
        if (!work_tick(i * 100 / plat_memory_count(), what))
            return false;
        uint32_t bytes;
        bool any_width;
        volatile uint32_t *p = plat_memory_map(i, &bytes, &any_width);
        if (!p)
            continue;
        dm_memtest_result r;
        dm_memtest_run(p, bytes, any_width ? DM_MT_ALL : DM_MT_ALL & ~DM_MT_BYTES, NULL, NULL, NULL, &r);
        plat_memory_unmap(i);
        tell(ctx, plat_memory_name(i), &r);
    }
    return true;
}

bool memory_ask(bool all, memory_tell tell, void *ctx)
{
    return main_ram(all, tell, ctx) && other_memories(tell, ctx);
}

// ---------------------------------------------------------------------------

static void tell_section(void *ctx, const char *name, const dm_memtest_result *r)
{
    dm_section *s = ctx;
    if (!r)
    {
        sec_skip(s, "Could not reserve RAM for the test");
        return;
    }
    if (s->nlines == 0)
    {
        A.mem_main = *r; // "Last RAM test" in System Info
        A.mem_done = true;
    }
    dm_memtest_report(r, s, name);
}

bool run_memory(bool deep)
{
    dm_section *s = sec_begin(SEC_MEMORY);
    work_begin("Memory Test", "Testing main RAM...");
    const bool done = memory_ask(deep, tell_section, s);
    work_end();
    if (!done)
    {
        sec_clear(s);
        sec_skip(s, "Cancelled");
        sec_end(s);
        return false;
    }
    sec_kv(s, ST_NONE, "Total RAM", "%d MB (%s)", A.con.ram_mb, A.hw.dsi_mode ? "DSi mode" : "DS mode");
    if (!deep)
        sec_note(s, "Quick test of 1 MB. All Tests > Chips has the full test.");
    sec_end(s);
    return true;
}
