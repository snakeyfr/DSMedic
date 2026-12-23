// DS Medic - what the parts of the FAT reader (fat_*.c) share.
// SPDX-License-Identifier: MIT
#ifndef DM_FAT_PARTS_H
#define DM_FAT_PARTS_H

#include "dm_fat.h"

// An entry of the FAT as it is on the disk (dm_fat_next() makes sense of it).
uint32_t dm_fat_raw(dm_fat *v, uint32_t c, int copy);
// The 8.3 name of a 32-byte folder entry, as "NAME.EXT".
void dm_fat_short_name(const uint8_t *e, char *out);

#endif // DM_FAT_PARTS_H
