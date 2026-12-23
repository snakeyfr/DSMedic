// DS Medic - the partition table (MBR) of a card or of the NAND.
// SPDX-License-Identifier: MIT
#include "dm_fat.h"
#include "lang.h"

#include <string.h>

bool dm_mbr_parse(const uint8_t s[512], dm_mbr *m)
{
    memset(m, 0, sizeof(*m));
    m->sig_ok = s[510] == 0x55 && s[511] == 0xAA;
    m->disk_sig = dm_rd32le(s + 0x1B8);
    for (int i = 0; i < 4; i++)
    {
        const uint8_t *e = s + 0x1BE + i * 16;
        dm_mbr_part *p = &m->p[i];
        p->status = e[0];
        memcpy(p->chs_start, e + 1, 3);
        p->type = e[4];
        memcpy(p->chs_end, e + 5, 3);
        p->lba = dm_rd32le(e + 8);
        p->sectors = dm_rd32le(e + 12);
        if (p->type != 0 && p->sectors != 0)
            m->nparts++;
    }
    return m->sig_ok;
}

const char *dm_part_type_name(uint8_t t)
{
    switch (t)
    {
        case 0x00:
            return N_("empty");
        case 0x01:
            return "FAT12";
        case 0x04:
            return "FAT16 <32MB";
        case 0x05:
        case 0x0F:
            return N_("extended");
        case 0x06:
            return "FAT16";
        case 0x07:
            return "NTFS/exFAT";
        case 0x0B:
            return "FAT32 (CHS)";
        case 0x0C:
            return "FAT32 (LBA)";
        case 0x0E:
            return "FAT16 (LBA)";
        case 0x83:
            return "Linux";
        case 0xEE:
            return "GPT protective";
        default:
            return N_("other");
    }
}
