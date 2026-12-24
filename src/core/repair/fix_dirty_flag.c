// DS Medic - takes the "not safely removed" mark off a file system that has no errors.
//
// The mark is the bit ClnShutBitMask in the second entry of the FAT (Microsoft
// FAT specification, 4.2). It is cleared when a system mounts the volume and set
// again when it is unmounted cleanly.
// SPDX-License-Identifier: MIT
#include "fatfix_parts.h"

bool dm_fix_plan_dirty(dm_fat *v, dm_changeset *cs, dm_progress_fn cb, void *ctx, char *why, size_t wl)
{
    bool clean = true, noerr = true;
    if (!dm_fat_dirty_flags(v, &clean, &noerr))
    {
        WHY("Read error in the FAT area.");
        return false;
    }
    if (clean)
    {
        WHY("The volume is already marked as cleanly removed.");
        return false;
    }
    if (v->boot_flags & 1)
    {
        WHY("This mark is in the boot sector, which DS Medic does not change. Check the card on a PC.");
        return false;
    }
    dm_chk_result r;
    if (!fix_check_copy(v, 0, &r, NULL, cb, ctx))
    {
        WHY("The file system check was cancelled or failed.");
        return false;
    }
    if (dm_chk_errors(&r) || r.truncated)
    {
        WHY("The file system has errors, so the warning is kept. Check the card on a PC (chkdsk / fsck).");
        return false;
    }
    for (int k = 0; k < v->num_fats; k++)
    {
        uint8_t *p = dm_cs_sector(cs, v->fat_lba + (uint32_t)k * v->fat_size);
        if (!p)
        {
            WHY("Read error in the FAT area.");
            return false;
        }
        if (v->type == DM_FS_FAT32)
            dm_wr32le(p + 4, dm_rd32le(p + 4) | 0x08000000u);
        else
            dm_wr16le(p + 2, (uint16_t)(dm_rd16le(p + 2) | 0x8000u));
    }
    return true;
}

bool dm_fix_check_dirty(dm_fat *v, char *why, size_t wl)
{
    bool clean = false, noerr = false;
    dm_fat_drop_cache(v);
    if (!dm_fat_dirty_flags(v, &clean, &noerr) || !clean)
    {
        WHY("The volume is still marked as not safely removed.");
        return false;
    }
    return true;
}
