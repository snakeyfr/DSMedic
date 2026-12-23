// DS Medic on the console - the game card slot (Slot-1) and the GBA slot
// (Slot-2). Both are only read.
// SPDX-License-Identifier: MIT
#include "ds.h"

#include <string.h>

bool plat_slot2_present(void)
{
    if (isDSiMode())
        return false;
    sysSetCartOwner(BUS_OWNER_ARM9);
    vu16 *rom = (vu16 *)0x08000000;
    uint16_t fixed = rom[0xB2 / 2];
    return (fixed & 0xFF) == 0x96;
}

bool plat_slot2_read(uint32_t off, void *buf, uint32_t len)
{
    if (isDSiMode())
        return false;
    sysSetCartOwner(BUS_OWNER_ARM9);
    vu16 *rom = (vu16 *)(0x08000000 + (off & ~1u));
    uint8_t *dst = buf;
    for (uint32_t i = 0; i < len; i += 2)
    {
        uint16_t v = rom[i / 2];
        dst[i] = (uint8_t)v;
        if (i + 1 < len)
            dst[i + 1] = (uint8_t)(v >> 8);
    }
    return true;
}

bool plat_slot1_status(uint16_t *scfg_mc, bool *inserted)
{
    if (!isDSiMode())
        return false;
    uint16_t mc = R9_SCFG_MC;
    if (scfg_mc)
        *scfg_mc = mc;
    if (inserted)
        *inserted = (mc & 1) == 0;
    return true;
}

// The game card test. libnds waits for the slot's power switch without a limit, so it must not be asked when the
// loader has locked the switch (SCFG_EXT7 bit 31).
static int g_slot1_was = -1; // power state before the test, 2 = on

bool plat_slot1_can(const dm_hwinfo *hw)
{
    return isDSiMode() && strncmp(ds_root, "sd:", 3) == 0 && hw->a7.scfg_ok && (hw->a7.scfg_ext7 & (1u << 31));
}

void plat_slot1_restart(void)
{
    if (g_slot1_was < 0)
        g_slot1_was = (R9_SCFG_MC >> 2) & 3;
    disableSlot1();
    enableSlot1();
    for (int i = 0; i < 28; i++) // 150 ms until it is off, 10 ms for the reset, 270 ms for the slowest cards
        swiWaitForVBlank();
}

void plat_slot1_header(uint8_t header[512])
{
    static uint32_t buf[512 / 4];
    bool arm7 = REG_EXMEMCNT & ARM7_OWNS_CARD;
    sysSetCardOwner(BUS_OWNER_ARM9);
    memset(buf, 0xFF, sizeof(buf));
    cardReadHeader((u8 *)buf);
    if (arm7)
        sysSetCardOwner(BUS_OWNER_ARM7);
    memcpy(header, buf, 512);
}

void plat_slot1_end(void)
{
    if (g_slot1_was >= 0 && g_slot1_was != 2)
        disableSlot1();
    g_slot1_was = -1;
}
