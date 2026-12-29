// DS Medic in the simulator - registers, the header of the .nds file and the
// memories that can be tested.
// SPDX-License-Identifier: MIT
#include "sim.h"
#include "hash.h"

#include <stdlib.h>
#include <string.h>

void plat_regs_read(plat_regs *r)
{
    memset(r, 0, sizeof(*r));
    r->valid = true;
    r->dispcnt_a = 0x00010805;
    r->dispcnt_b = 0x00010805;
    r->dispstat = 0x0008;
    r->vcount = (uint16_t)(sim_frames % 263);
    r->keyinput = (uint16_t)(~sim_in.held & 0x3FF);
    r->powcnt1 = 0x820F;
    r->exmemcnt = prof_dsi_mode() ? 0xE880 : 0x6800;
    static const uint8_t v[9] = { 0x81, 0x00, 0x84, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00 };
    memcpy(r->vramcnt, v, 9);
    r->wramcnt = 3;
    r->ime = 1;
    r->ie = 0x00040001;
    r->iflags = 0;
    r->cp15_id = 0x41059461;
    r->cp15_cache = 0x0F0D2112;
    r->cp15_tcm = 0x00140180;
    r->cp15_ctrl = 0x0005707D;
    r->itcm_reg = 0x00000020;
    r->dtcm_reg = 0x0080000A;
    r->sp = 0x00803EC0;
}

bool plat_own_header(uint8_t h[0x200])
{
    memset(h, 0, 0x200);
    memcpy(h, "HOMEBREW", 8);
    memcpy(h + 0x0C, "####", 4);
    h[0x12] = 0x02;
    h[0x14] = 0x02;
    h[0x1C] = 0x01;
    dm_wr32le(h + 0x20, 0x4000);
    dm_wr32le(h + 0x24, 0x02000800);
    dm_wr32le(h + 0x28, 0x02000000);
    dm_wr32le(h + 0x2C, 0x56C14);
    dm_wr32le(h + 0x84, 0x4000);
    dm_wr16le(h + 0x15E, dm_crc16(0xFFFF, h, 0x15E));
    return true;
}

const char *plat_wifi_lib_version(void)
{
    return "DSWiFi 0.4.2 (simulated)";
}

volatile uint32_t *plat_uncached(void *p, uint32_t len)
{
    (void)len;
    return p;
}

static const struct
{
    const char *name;
    uint32_t bytes;
    bool any_width;
} k_memories[] = {
    { "VRAM B", 128 * 1024, false }, { "VRAM D", 128 * 1024, false },       { "VRAM E", 64 * 1024, false },
    { "VRAM F", 16 * 1024, false },  { "VRAM G", 16 * 1024, false },        { "VRAM H", 32 * 1024, false },
    { "VRAM I", 16 * 1024, false },  { "Palettes", 2 * 1024, false },       { "Sprite memory", 2 * 1024, false },
    { "Fast memory (ITCM)", 30 * 1024, true }, { "Fast memory (DTCM)", 6 * 1024, true },
};
static uint32_t *g_memory;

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
    *bytes = k_memories[i].bytes;
    *any_width = k_memories[i].any_width;
    g_memory = malloc(*bytes);
    return g_memory;
}

void plat_memory_unmap(int i)
{
    (void)i;
    free(g_memory);
}
