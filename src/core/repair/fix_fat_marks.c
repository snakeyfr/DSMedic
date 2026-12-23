// DS Medic - repairs what a FAT file system says about itself: "not safely
// removed", the free space it has noted down, and the spare copy of its boot
// sector.
// SPDX-License-Identifier: MIT
#include "fatfix_parts.h"

#include <string.h>

bool dm_fix_plan_dirty(dm_fat *v, dm_changeset *cs, dm_progress_fn cb, void *ctx, char *why, size_t wl)
{
    bool clean = true, noerr = true;
    if (v->type == DM_FS_FAT12 || !dm_fat_dirty_flags(v, &clean, &noerr))
    {
        WHY("This volume has no shutdown flag.");
        return false;
    }
    if (clean)
    {
        WHY("The volume is already marked as cleanly removed.");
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

// ---------------------------------------------------------------------------
// FSInfo

bool fix_fsinfo_ok(const dm_fat *v)
{
    return v->type == DM_FS_FAT32 && v->fsinfo_sector != 0 && v->fsinfo_sector != 0xFFFF &&
           v->fsinfo_sector < v->reserved && v->fsinfo_sector != v->backup_boot;
}

bool dm_fix_plan_fsinfo(dm_fat *v, dm_changeset *cs, char *why, size_t wl)
{
    if (!fix_fsinfo_ok(v))
    {
        WHY("The boot sector does not point to a usable FSInfo sector, and DS Medic does not change boot "
            "sectors.");
        return false;
    }
    dm_fsinfo fi;
    if (dm_fat_fsinfo(v, &fi) && fi.sig_ok)
    {
        WHY("The FSInfo sector is fine.");
        return false;
    }
    dm_fat_usage u;
    v->active_copy = 0;
    if (!dm_fat_count(v, &u, NULL, NULL))
    {
        WHY("The FAT could not be read.");
        return false;
    }
    uint8_t s[512];
    memset(s, 0, sizeof(s));
    dm_wr32le(s, 0x41615252u);
    dm_wr32le(s + 484, 0x61417272u);
    dm_wr32le(s + 488, u.free_clusters);
    dm_wr32le(s + 492, 0xFFFFFFFFu); // no hint: drivers start searching at cluster 2
    dm_wr32le(s + 508, 0xAA550000u);
    if (!dm_cs_put(cs, v->part_lba + v->fsinfo_sector, s))
    {
        WHY("Out of memory.");
        return false;
    }
    return true;
}

bool dm_fix_check_fsinfo(dm_fat *v, char *why, size_t wl)
{
    dm_fsinfo fi;
    if (!dm_fat_fsinfo(v, &fi) || !fi.sig_ok)
    {
        WHY("The FSInfo sector is still damaged.");
        return false;
    }
    return true;
}

// ---------------------------------------------------------------------------
// backup boot sector

bool dm_fix_plan_backup_boot(dm_fat *v, dm_changeset *cs, char *why, size_t wl)
{
    int st = dm_fat_backup_boot_ok(v);
    if (st < 0)
    {
        WHY("This volume has no usable backup boot sector.");
        return false;
    }
    if (st == 1)
    {
        WHY("The backup boot sector already matches.");
        return false;
    }
    if (v->backup_boot == v->fsinfo_sector || v->backup_boot < 2)
    {
        WHY("The backup boot sector position is unusual.");
        return false;
    }
    uint8_t s[512];
    if (!dm_bd_read(v->bd, v->part_lba, 1, s) || s[510] != 0x55 || s[511] != 0xAA)
    {
        WHY("The primary boot sector could not be read or is not valid.");
        return false;
    }
    if (!dm_cs_put(cs, v->part_lba + v->backup_boot, s))
    {
        WHY("Out of memory.");
        return false;
    }
    return true;
}

bool dm_fix_check_backup_boot(dm_fat *v, char *why, size_t wl)
{
    if (dm_fat_backup_boot_ok(v) != 1)
    {
        WHY("The backup boot sector still differs.");
        return false;
    }
    return true;
}
