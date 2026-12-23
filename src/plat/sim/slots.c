// DS Medic in the simulator - the game card slot (Slot-1) and the GBA slot
// (Slot-2).
// SPDX-License-Identifier: MIT
#include "sim.h"
#include "hash.h"

#include <stdlib.h>
#include <string.h>

static uint8_t g_gba[0xC0];

bool plat_slot2_present(void)
{
    if (O.prof != P_DSLITE)
        return false;
    memset(g_gba, 0, sizeof(g_gba));
    memcpy(g_gba + 0xA0, "DSMEDIC TEST", 12);
    memcpy(g_gba + 0xAC, "BDME", 4);
    memcpy(g_gba + 0xB0, "01", 2);
    g_gba[0xB2] = 0x96;
    int chk = 0;
    for (int i = 0xA0; i <= 0xBC; i++)
        chk -= g_gba[i];
    g_gba[0xBD] = (uint8_t)((chk - 0x19) & 0xFF);
    return true;
}

bool plat_slot2_read(uint32_t off, void *buf, uint32_t len)
{
    if (O.prof != P_DSLITE || off + len > sizeof(g_gba))
        return false;
    plat_slot2_present();
    memcpy(buf, g_gba + off, len);
    return true;
}

bool plat_slot1_status(uint16_t *scfg_mc, bool *inserted)
{
    if (!prof_dsi_mode())
        return false;
    bool empty = strcmp(O.slot1, "empty") == 0;
    if (scfg_mc)
        *scfg_mc = empty ? 0x0001 : 0x0008;
    if (inserted)
        *inserted = !empty;
    return true;
}

bool plat_slot1_can(const dm_hwinfo *hw)
{
    (void)hw;
    return on_dsi_sd() && strcmp(O.slot1, "locked") != 0;
}

void plat_slot1_restart(void)
{
    sim_us += 470000;
}

// --slot1 WHAT: "empty", "locked", "silent", or N: every Nth read has a wrong bit (0: none). The card is a made-up game.
void plat_slot1_header(uint8_t header[512])
{
    static int reads;
    memset(header, 0, 512);
    memcpy(header, "MEDIC TEST\0\0ADME01", 18);
    header[0x2D] = 0x10; // size of its ARM9 program
    dm_wr16le(header + 0x15C, 0xCF56);
    dm_wr16le(header + 0x15E, dm_crc16(0xFFFF, header, 0x15E));
    sim_us += 15000;
    int n = atoi(O.slot1);
    if (strcmp(O.slot1, "silent") == 0)
        memset(header, 0xFF, 512);
    else if (n && ++reads % n == 0)
        header[(reads * 37) % 512] ^= 0x10;
}

void plat_slot1_end(void) {}
