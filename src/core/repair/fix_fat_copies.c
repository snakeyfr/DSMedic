// DS Medic - repairs copies of the FAT that differ: one is copied over the others.
//
// It is the first copy, the one every system reads (fsck.fat's first choice
// too), unless the file system has fewer errors when it is read through another one.
// SPDX-License-Identifier: MIT
#include "fatfix_parts.h"

#include <stdlib.h>
#include <string.h>

uint32_t dm_chk_errors(const dm_chk_result *r)
{
    return r->dir_errors + r->cross_links + r->loops + r->bad_chains + r->size_mismatch + r->bad_entries;
}

bool fix_is_alloc(uint32_t n)
{
    return n != 0 && n != 1 && n != DM_FAT_BAD && n != DM_FAT_ERR && !(n >= 0x0FFFFFF0u && n <= 0x0FFFFFF6u);
}

bool fix_fsinfo_ok(const dm_fat *v)
{
    return v->type == DM_FS_FAT32 && v->fsinfo_sector != 0 && v->fsinfo_sector != 0xFFFF &&
           v->fsinfo_sector < v->reserved && v->fsinfo_sector != v->backup_boot;
}

bool fix_copies_identical(dm_fat *v, char *why, size_t wl)
{
    for (int k = 1; k < v->num_fats; k++)
    {
        int32_t d = dm_fat_compare_copies(v, k, NULL, NULL);
        if (d < 0)
        {
            WHY("The FAT copies could not be read.");
            return false;
        }
        if (d > 0)
        {
            WHY("The FAT copies differ. Repair them first.");
            return false;
        }
    }
    return true;
}

bool fix_check_copy(dm_fat *v, int copy, dm_chk_result *r, uint8_t **refmap, dm_progress_fn cb, void *ctx)
{
    dm_chk_opts o;
    memset(&o, 0, sizeof(o));
    o.cb = cb;
    o.ctx = ctx;
    o.keep_refmap = refmap;
    v->active_copy = (uint8_t)copy;
    v->one_copy = true;
    dm_fat_drop_cache(v);
    bool ok = dm_fat_check(v, &o, r);
    v->active_copy = 0;
    v->one_copy = false;
    dm_fat_drop_cache(v);
    return ok && !r->cancelled;
}

// ---------------------------------------------------------------------------
// FAT copies

bool dm_fix_plan_fat_sync(dm_fat *v, dm_changeset *cs, int *src, uint32_t *nsec, uint32_t *src_errors,
                          dm_progress_fn cb, void *ctx, char *why, size_t wl)
{
    int src_l;
    uint32_t nsec_l, err_l;
    if (!src)
        src = &src_l;
    if (!nsec)
        nsec = &nsec_l;
    if (!src_errors)
        src_errors = &err_l;
    *src = 0;
    *nsec = 0;
    *src_errors = 0;
    if (v->num_fats < 2)
    {
        WHY("This volume has only one FAT.");
        return false;
    }
    if (v->num_fats > 4)
    {
        WHY("Unusual number of FAT copies (%u).", v->num_fats);
        return false;
    }
    // Check the file system as seen through each copy.
    for (int k = 0; k < v->num_fats; k++)
    {
        dm_chk_result r;
        if (!fix_check_copy(v, k, &r, NULL, cb, ctx))
        {
            WHY("The check of FAT copy %d was cancelled or failed.", k + 1);
            return false;
        }
        if (r.truncated)
        {
            WHY("The volume is too large to check completely.");
            return false;
        }
        uint32_t errors = dm_chk_errors(&r);
        if (k == 0 || errors < *src_errors)
        {
            *src = k;
            *src_errors = errors;
        }
    }
    // Plan: every sector of the other copies that differs from the source.
    enum
    {
        CHUNK = 16
    };
    uint8_t *a = (uint8_t *)malloc(CHUNK * 512 * 2);
    if (!a)
    {
        WHY("Out of memory.");
        return false;
    }
    uint8_t *b = a + CHUNK * 512;
    for (int k = 0; k < v->num_fats; k++)
    {
        if (k == *src)
            continue;
        for (uint32_t s = 0; s < v->fat_size; s += CHUNK)
        {
            uint32_t n = DM_MIN((uint32_t)CHUNK, v->fat_size - s);
            uint32_t src_lba = v->fat_lba + (uint32_t)*src * v->fat_size + s;
            uint32_t dst_lba = v->fat_lba + (uint32_t)k * v->fat_size + s;
            if (!dm_bd_read(v->bd, src_lba, n, a) || !dm_bd_read(v->bd, dst_lba, n, b))
            {
                free(a);
                WHY("Read error in the FAT area.");
                return false;
            }
            for (uint32_t i = 0; i < n; i++)
                if (memcmp(a + i * 512, b + i * 512, 512) != 0)
                {
                    if (!dm_cs_put(cs, dst_lba + i, a + i * 512))
                    {
                        free(a);
                        WHY("Out of memory.");
                        return false;
                    }
                    (*nsec)++;
                }
            if (cb && (s % 1024) == 0)
                cb(ctx, (int)((uint64_t)s * 100 / v->fat_size), "Comparing FAT copies");
        }
    }
    free(a);
    if (*nsec == 0)
    {
        WHY("The FAT copies are already identical.");
        return false;
    }
    return true;
}

bool dm_fix_check_fat_sync(dm_fat *v, uint32_t errors_before, char *why, size_t wl)
{
    dm_fat_drop_cache(v);
    if (!fix_copies_identical(v, why, wl))
        return false;
    dm_chk_result r;
    if (!fix_check_copy(v, 0, &r, NULL, NULL, NULL))
    {
        WHY("The file system check after the repair failed.");
        return false;
    }
    if (dm_chk_errors(&r) > errors_before)
    {
        WHY("The file system has more errors than before.");
        return false;
    }
    return true;
}
