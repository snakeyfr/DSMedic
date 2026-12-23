// DS Medic on the console - RAM and video RAM for the memory test, past the
// cache so that the test reaches the chips.
// SPDX-License-Identifier: MIT
#include "ds.h"

#include <unistd.h>

#include <malloc.h>

uint32_t plat_heap_free(void)
{
    struct mallinfo mi = mallinfo();
    uint8_t *brk = sbrk(0);
    uint32_t top = (uint32_t)(getHeapLimit() - brk);
    return top + (uint32_t)mi.fordblks;
}

// ---------------------------------------------------------------------------
// VRAM test banks (A and C hold the screens)

typedef struct
{
    const char *name;
    vu8 *cr;
    uint32_t lcdc;
    uint32_t size;
} vbank;

static const vbank g_vbanks[] = {
    { "VRAM B (128 KB)", &VRAM_B_CR, 0x06820000, 128 * 1024 }, { "VRAM D (128 KB)", &VRAM_D_CR, 0x06860000, 128 * 1024 },
    { "VRAM E (64 KB)", &VRAM_E_CR, 0x06880000, 64 * 1024 },   { "VRAM F (16 KB)", &VRAM_F_CR, 0x06890000, 16 * 1024 },
    { "VRAM G (16 KB)", &VRAM_G_CR, 0x06894000, 16 * 1024 },   { "VRAM H (32 KB)", &VRAM_H_CR, 0x06898000, 32 * 1024 },
    { "VRAM I (16 KB)", &VRAM_I_CR, 0x068A0000, 16 * 1024 },
};
static uint8_t g_vsave[8];

int plat_vram_count(void)
{
    return (int)DM_ARRAY_LEN(g_vbanks);
}

const char *plat_vram_name(int i)
{
    return g_vbanks[i].name;
}

volatile uint32_t *plat_vram_map(int i, uint32_t *bytes)
{
    const vbank *b = &g_vbanks[i];
    g_vsave[i] = *b->cr;
    *b->cr = VRAM_ENABLE; // LCDC mode (MST 0)
    *bytes = b->size;
    return (volatile uint32_t *)b->lcdc;
}

void plat_vram_unmap(int i)
{
    *g_vbanks[i].cr = g_vsave[i];
}

volatile uint32_t *plat_uncached(void *p, uint32_t len)
{
    DC_FlushRange(p, len);
    DC_InvalidateRange(p, len);
    return (volatile uint32_t *)memUncached(p);
}
