// DS Medic - frees lost clusters: space that is marked as used and belongs to
// no file.
// SPDX-License-Identifier: MIT
#include "fatfix_parts.h"

#include <stdlib.h>

bool dm_fix_plan_lost(dm_fat *v, dm_changeset *cs, uint32_t *freed, dm_progress_fn cb, void *ctx, char *why,
                      size_t wl)
{
    uint32_t freed_l;
    if (!freed)
        freed = &freed_l;
    *freed = 0;
    if (!fix_copies_identical(v, why, wl))
        return false;
    dm_chk_result r;
    uint8_t *ref = NULL;
    if (!fix_check_copy(v, 0, &r, &ref, cb, ctx) || !ref)
    {
        free(ref);
        WHY("The whole volume could not be checked, so lost clusters cannot be told apart safely.");
        return false;
    }
    if (dm_chk_errors(&r) || r.truncated)
    {
        free(ref);
        WHY("The file system has other errors. Fix those on a PC first (chkdsk / fsck).");
        return false;
    }
    if (r.lost_clusters == 0)
    {
        free(ref);
        WHY("No lost clusters were found.");
        return false;
    }
    uint32_t last = v->num_clusters + 2;
    for (uint32_t c = 2; c < last; c++)
    {
        if (ref[c >> 3] & (1u << (c & 7)))
            continue;
        uint32_t n = dm_fat_next(v, c, 0);
        if (n == DM_FAT_ERR)
        {
            free(ref);
            WHY("Read error in the FAT area.");
            return false;
        }
        if (!fix_is_alloc(n))
            continue;
        if (!dm_cs_fat_set(cs, v, -1, c, 0))
        {
            free(ref);
            WHY("Out of memory.");
            return false;
        }
        (*freed)++;
        if (cb && (c & 0x3FFF) == 0)
            cb(ctx, (int)((uint64_t)c * 100 / last), "Planning");
    }
    free(ref);
    if (*freed != r.lost_clusters)
    {
        WHY("The lost cluster count changed while planning.");
        return false;
    }
    // Keep a valid FSInfo free count in step.
    dm_fsinfo fi;
    if (v->type == DM_FS_FAT32 && fix_fsinfo_ok(v) && dm_fat_fsinfo(v, &fi) && fi.sig_ok)
    {
        dm_fat_usage u;
        if (!dm_fat_count(v, &u, NULL, NULL))
        {
            WHY("The FAT could not be read.");
            return false;
        }
        uint8_t *p = dm_cs_sector(cs, v->part_lba + v->fsinfo_sector);
        if (!p)
        {
            WHY("The FSInfo sector could not be read.");
            return false;
        }
        dm_wr32le(p + 488, u.free_clusters + *freed);
    }
    return true;
}

bool dm_fix_check_lost(dm_fat *v, char *why, size_t wl)
{
    dm_chk_result r;
    dm_fat_drop_cache(v);
    if (!fix_check_copy(v, 0, &r, NULL, NULL, NULL))
    {
        WHY("The file system check after the repair failed.");
        return false;
    }
    if (r.lost_clusters || dm_chk_errors(&r))
    {
        WHY("The file system still reports problems.");
        return false;
    }
    return fix_copies_identical(v, why, wl);
}
