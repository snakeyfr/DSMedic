// DS Medic - reads the FAT itself, the table that says which cluster comes
// after which one, and counts what is free in it.
// SPDX-License-Identifier: MIT
#include "dm_fat.h"
#include "fat_parts.h"

#include <string.h>

static const uint8_t *fat_sector(dm_fat *v, int copy, uint32_t fat_sec)
{
    if (fat_sec >= v->fat_size)
        return NULL;
    uint32_t base = (fat_sec / DM_FAT_CACHE_SECTORS) * DM_FAT_CACHE_SECTORS;
    uint32_t lba = v->fat_lba + (uint32_t)copy * v->fat_size + base;
    if (!v->cache_valid || v->cache_lba != lba)
    {
        uint32_t n = DM_MIN((uint32_t)DM_FAT_CACHE_SECTORS, v->fat_size - base);
        if (!dm_bd_read(v->bd, lba, n, v->cache))
        {
            v->cache_valid = false;
            v->io_errors++;
            return NULL;
        }
        v->cache_lba = lba;
        v->cache_n = n;
        v->cache_valid = true;
    }
    return v->cache + (fat_sec - base) * 512;
}

static int fat_byte(dm_fat *v, int copy, uint32_t off)
{
    const uint8_t *p = fat_sector(v, copy, off / 512);
    return p ? p[off % 512] : -1;
}

uint32_t dm_fat_raw(dm_fat *v, uint32_t c, int copy)
{
    if (v->type == DM_FS_FAT32)
    {
        const uint8_t *p = fat_sector(v, copy, (c * 4) / 512);
        return p ? dm_rd32le(p + (c * 4) % 512) : DM_FAT_ERR;
    }
    if (v->type == DM_FS_FAT16)
    {
        const uint8_t *p = fat_sector(v, copy, (c * 2) / 512);
        return p ? dm_rd16le(p + (c * 2) % 512) : DM_FAT_ERR;
    }
    uint32_t off = c + c / 2;
    int b0 = fat_byte(v, copy, off), b1 = fat_byte(v, copy, off + 1);
    if (b0 < 0 || b1 < 0)
        return DM_FAT_ERR;
    uint32_t val = (uint32_t)b0 | ((uint32_t)b1 << 8);
    return (c & 1) ? (val >> 4) : (val & 0xFFF);
}

uint32_t dm_fat_next(dm_fat *v, uint32_t c, int copy)
{
    uint32_t r = dm_fat_raw(v, c, copy);
    if (r == DM_FAT_ERR)
        return r;
    if (v->type == DM_FS_FAT32)
        return r & 0x0FFFFFFF;
    uint32_t top = v->type == DM_FS_FAT16 ? 0xFFF0 : 0xFF0;
    if (r >= top)
        return 0x0FFFFFF0u | (r & 0xF); // reserved, bad (7) or EOC (8-F)
    return r;
}

uint32_t dm_fat_follow(dm_fat *v, uint32_t c)
{
    uint32_t next;
    while ((next = dm_fat_next(v, c, v->active_copy)) == DM_FAT_ERR && !v->one_copy && v->active_copy + 1 < v->num_fats)
        v->active_copy++;
    return next;
}

bool dm_fat_count(dm_fat *v, dm_fat_usage *u, dm_progress_fn cb, void *ctx)
{
    memset(u, 0, sizeof(*u));
    uint32_t last = v->num_clusters + 2;
    for (uint32_t c = 2; c < last; c++)
    {
        uint32_t n = dm_fat_follow(v, c);
        if (n == DM_FAT_ERR)
        {
            u->io_error = true;
            return false;
        }
        if (n == 0)
            u->free_clusters++;
        else if (n == DM_FAT_BAD)
            u->bad_clusters++;
        else if (n == 1 || (n >= 0x0FFFFFF0u && n <= 0x0FFFFFF6u))
            u->reserved_clusters++;
        else
            u->used_clusters++;
        if (cb && (c & 0x3FFF) == 0)
        {
            if (!cb(ctx, (int)((uint64_t)c * 100 / last), "Counting clusters"))
            {
                u->cancelled = true;
                return false;
            }
        }
    }
    return true;
}
