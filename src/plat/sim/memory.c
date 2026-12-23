// DS Medic in the simulator - registers, the header of the .nds file and video
// RAM.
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
} k_vram[] = {
    { "VRAM B (128 KB)", 128 * 1024 }, { "VRAM D (128 KB)", 128 * 1024 }, { "VRAM E (64 KB)", 64 * 1024 },
    { "VRAM F (16 KB)", 16 * 1024 },   { "VRAM G (16 KB)", 16 * 1024 },   { "VRAM H (32 KB)", 32 * 1024 },
    { "VRAM I (16 KB)", 16 * 1024 },
};
static uint32_t *g_vram[7];

int plat_vram_count(void)
{
    return (int)DM_ARRAY_LEN(k_vram);
}

const char *plat_vram_name(int i)
{
    return (i >= 0 && i < plat_vram_count()) ? k_vram[i].name : "?";
}

volatile uint32_t *plat_vram_map(int i, uint32_t *bytes)
{
    if (i < 0 || i >= plat_vram_count())
        return NULL;
    if (!g_vram[i])
        g_vram[i] = malloc(k_vram[i].bytes);
    *bytes = k_vram[i].bytes;
    return g_vram[i];
}

void plat_vram_unmap(int i)
{
    (void)i;
}
