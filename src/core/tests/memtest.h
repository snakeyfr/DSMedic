// DS Medic - RAM / VRAM test patterns.
// SPDX-License-Identifier: MIT
#ifndef DM_MEMTEST_H
#define DM_MEMTEST_H

#include "dm_common.h"
#include "dm_fat.h" // dm_progress_fn
#include "report.h"

// Optional accessors (fault injection in host tests). NULL = direct access.
typedef struct
{
    void (*wr32)(void *ctx, volatile uint32_t *p, uint32_t v);
    uint32_t (*rd32)(void *ctx, volatile uint32_t *p);
    void *ctx;
} dm_mem_ops;

typedef struct
{
    uint32_t bytes;
    uint32_t errors;
    uintptr_t first_bad;
    uint32_t expected, got;
    uint32_t stuck_high, stuck_low; // OR of bits seen stuck
    char failed_test[24];
    uint32_t ms;
    bool cancelled;
    int tests_run;
} dm_memtest_result;

enum
{
    DM_MT_DATABUS = 1,
    DM_MT_ADDRBUS = 2,
    DM_MT_PATTERNS = 4,
    DM_MT_ADDRESS = 8,
    DM_MT_RANDOM = 16,
    DM_MT_BYTES = 32, // byte/halfword lanes (not for VRAM)
    DM_MT_MARCH = 64,
    DM_MT_ALL = 127,
};

bool dm_memtest_run(volatile uint32_t *base, uint32_t bytes, int tests, const dm_mem_ops *ops, dm_progress_fn cb,
                    void *ctx, dm_memtest_result *r);
// For cells that lose what they hold: fills the memory, leaves it alone for so long, and looks again. Once with every
// bit 1 and once with every bit 0. Adds to the result r of dm_memtest_run().
bool dm_memtest_keep(volatile uint32_t *base, uint32_t bytes, uint32_t wait_ms, const dm_mem_ops *ops,
                     dm_progress_fn cb, void *ctx, dm_memtest_result *r);
void dm_memtest_report(const dm_memtest_result *r, dm_section *s, const char *region);

#endif // DM_MEMTEST_H
