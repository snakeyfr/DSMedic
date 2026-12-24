// DS Medic - data shared by the ARM7 core and the ARM9 decoders.
// SPDX-License-Identifier: MIT
#include "hwinfo.h"

// DSi power controller (BPTWL, I2C device 4Ah) registers dumped by the
// ARM7. 10h (IRQ flags, cleared on read) is listed for completeness but is
// never read.
const uint8_t dm_bptwl_regs[DM_BPTWL_NREGS] = {
    0x00, 0x01, 0x02, 0x10, 0x11, 0x12, 0x20, 0x21, 0x30, 0x31, 0x40, 0x41, 0x60, 0x61, 0x62, 0x63,
    0x70, 0x71, 0x72, 0x73, 0x74, 0x75, 0x76, 0x77, 0x80, 0x81, 0x82, 0x83, 0x84, 0x85, 0x86, 0x87,
};

// The console ID is burned into the main chip. Two kinds of it are known in
// DSi consoles, 08Annnnn... and 082nnnnn...:
//   https://problemkaputt.de/gbatek-dsi-console-ids.htm
// All DSi XLs have the second kind, and their chip says "CPU TWL A":
//   https://nands.randommeaninglesscharacters.com/
//   https://dsibrew.org/wiki/Hardware
uint8_t dm_dsi_chip_version(uint32_t id_high)
{
    switch (id_high >> 20)
    {
        case 0x08A:
            return 1;
        case 0x082:
            return 2;
        default:
            return 0;
    }
}
