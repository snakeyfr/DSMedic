// DS Medic on the console - what the memory test works on: main RAM past the
// cache, so that the test reaches the chips, video memory, and the unused part
// of the small memories.
// SPDX-License-Identifier: MIT
#include "ds.h"

#include <malloc.h>
#include <stdlib.h>
#include <unistd.h>

uint32_t plat_heap_free(void)
{
    struct mallinfo mi = mallinfo();
    uint8_t *brk = sbrk(0);
    uint32_t top = (uint32_t)(getHeapLimit() - brk);
    return top + (uint32_t)mi.fordblks;
}

// ---------------------------------------------------------------------------
// The other memories. Video memory A and C hold the screens.

typedef struct
{
    const char *name;
    vu8 *bank;     // video memory: the register that gives it to the processor
    uint32_t base; // 0: see small_part()
    uint32_t size;
    bool keep;     // holds something that is needed again
    bool any_width;
} memory;

static const memory k_memories[] = {
    { "VRAM B", &VRAM_B_CR, 0x06820000, 128 * 1024, false, false },
    { "VRAM D", &VRAM_D_CR, 0x06860000, 128 * 1024, false, false },
    { "VRAM E", &VRAM_E_CR, 0x06880000, 64 * 1024, false, false },
    { "VRAM F", &VRAM_F_CR, 0x06890000, 16 * 1024, false, false },
    { "VRAM G", &VRAM_G_CR, 0x06894000, 16 * 1024, false, false },
    { "VRAM H", &VRAM_H_CR, 0x06898000, 32 * 1024, false, false },
    { "VRAM I", &VRAM_I_CR, 0x068A0000, 16 * 1024, false, false },
    { "Palettes", NULL, 0x05000000, 2 * 1024, true, false },
    { "Sprite memory", NULL, 0x07000000, 2 * 1024, true, false },
    { "Fast memory (ITCM)", NULL, 0, 0, false, true },
    { "Fast memory (DTCM)", NULL, 0, 0, false, true },
};
#define ITCM (DM_ARRAY_LEN(k_memories) - 2)
#define DTCM (DM_ARRAY_LEN(k_memories) - 1)

static uint8_t g_bank_was;
static uint32_t *g_kept;

// ITCM has the fast functions at its start, and DTCM the stack at its end, which grows down. This is the unused part of
// them. The test itself needs some stack too: 2 KB are left for it.
static uint32_t small_part(size_t i, uint32_t *bytes)
{
    // ITCM is 32 KB, and shows up again and again behind its end
    extern char __itcm_start[], __itcm_end[], __dtcm_start[];
    const uint32_t itcm = ((uint32_t)__itcm_end + 31) & ~31u, dtcm = (uint32_t)__dtcm_start;
    const uint32_t stack = (uint32_t)__builtin_frame_address(0) & ~31u;
    const uint32_t from = i == ITCM ? itcm : dtcm;
    const uint32_t to = i == ITCM ? (uint32_t)__itcm_start + ITCM_SIZE : stack - 2048;
    *bytes = to > from ? to - from : 0;
    return from;
}

int plat_memory_count(void)
{
    return (int)DM_ARRAY_LEN(k_memories);
}

const char *plat_memory_name(int i)
{
    return k_memories[i].name;
}

volatile uint32_t *plat_memory_map(int i, uint32_t *bytes, bool *any_width)
{
    const memory *m = &k_memories[i];
    uint32_t base = m->base;
    *bytes = m->size;
    *any_width = m->any_width;
    if (!base)
        base = small_part((size_t)i, bytes);
    if (*bytes < 64)
        return NULL;
    if (m->bank)
    {
        g_bank_was = *m->bank;
        *m->bank = VRAM_ENABLE; // given to the processor (GBATEK: MST 0)
    }
    if (m->keep)
    {
        g_kept = malloc(m->size);
        if (!g_kept)
            return NULL;
        for (uint32_t k = 0; k < m->size / 4; k++)
            g_kept[k] = ((vu32 *)base)[k];
    }
    return (volatile uint32_t *)base;
}

void plat_memory_unmap(int i)
{
    const memory *m = &k_memories[i];
    if (m->bank)
        *m->bank = g_bank_was;
    if (!m->keep)
        return;
    for (uint32_t k = 0; k < m->size / 4; k++)
        ((vu32 *)m->base)[k] = g_kept[k];
    free(g_kept);
}

volatile uint32_t *plat_uncached(void *p, uint32_t len)
{
    DC_FlushRange(p, len);
    DC_InvalidateRange(p, len);
    return (volatile uint32_t *)memUncached(p);
}
