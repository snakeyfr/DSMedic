// DS Medic - what a FAT file system says about itself: the free space it has
// noted down, "not shut down properly", and whether its two copies of the FAT
// and of the boot sector agree.
// SPDX-License-Identifier: MIT
#include "dm_fat.h"
#include "fat_parts.h"

#include <stdlib.h>
#include <string.h>

bool dm_fat_fsinfo(dm_fat *v, dm_fsinfo *fi)
{
    uint8_t s[512];
    memset(fi, 0, sizeof(*fi));
    if (v->type != DM_FS_FAT32 || v->fsinfo_sector == 0 || v->fsinfo_sector == 0xFFFF ||
        v->fsinfo_sector >= v->reserved)
        return false;
    if (!dm_bd_read(v->bd, v->part_lba + v->fsinfo_sector, 1, s))
    {
        v->io_errors++;
        return false;
    }
    fi->present = true;
    fi->sig_ok = dm_rd32le(s) == 0x41615252u && dm_rd32le(s + 484) == 0x61417272u && dm_rd32le(s + 508) == 0xAA550000u;
    fi->free_count = dm_rd32le(s + 488);
    fi->next_free = dm_rd32le(s + 492);
    return true;
}

// There are two places for these marks: the second entry of the FAT (FAT
// specification, 4.2), and a byte of the boot sector. Linux uses the latter
// (fs/fat/inode.c, fat_set_state()), and fsck.fat looks at both.
bool dm_fat_dirty_flags(dm_fat *v, bool *clean, bool *no_errors)
{
    *clean = !(v->boot_flags & 1);
    *no_errors = !(v->boot_flags & 2);
    if (v->type == DM_FS_FAT12)
        return true;
    uint32_t r = dm_fat_raw(v, 1, 0);
    if (r == DM_FAT_ERR)
        return false;
    *clean = *clean && (r & (v->type == DM_FS_FAT32 ? 0x08000000u : 0x8000u));
    *no_errors = *no_errors && (r & (v->type == DM_FS_FAT32 ? 0x04000000u : 0x4000u));
    return true;
}

int32_t dm_fat_compare_copies(dm_fat *v, int copy, dm_progress_fn cb, void *ctx)
{
    if (copy <= 0 || copy >= v->num_fats)
        return -1;
    enum
    {
        CHUNK = 16
    };
    uint8_t *a = (uint8_t *)malloc(CHUNK * 512 * 2);
    if (!a)
        return -1;
    uint8_t *b = a + CHUNK * 512;
    int32_t diff = 0;
    for (uint32_t s = 0; s < v->fat_size; s += CHUNK)
    {
        uint32_t n = DM_MIN((uint32_t)CHUNK, v->fat_size - s);
        if (!dm_bd_read(v->bd, v->fat_lba + s, n, a) ||
            !dm_bd_read(v->bd, v->fat_lba + (uint32_t)copy * v->fat_size + s, n, b))
        {
            v->io_errors++;
            free(a);
            return -1;
        }
        for (uint32_t i = 0; i < n; i++)
            if (memcmp(a + i * 512, b + i * 512, 512) != 0)
                diff++;
        if (cb && (s % 128) == 0 && !cb(ctx, (int)((uint64_t)s * 100 / v->fat_size), "Comparing FAT copies"))
        {
            free(a);
            return DM_FATCMP_STOPPED;
        }
    }
    free(a);
    return diff;
}

int dm_fat_backup_boot_ok(dm_fat *v)
{
    if (v->type != DM_FS_FAT32 || v->backup_boot == 0 || v->backup_boot == 0xFFFF || v->backup_boot >= v->reserved)
        return -1;
    uint8_t a[512], b[512];
    if (!dm_bd_read(v->bd, v->part_lba, 1, a) || !dm_bd_read(v->bd, v->part_lba + v->backup_boot, 1, b))
    {
        v->io_errors++;
        return -1;
    }
    a[65] = b[65]; // the marks above: Linux changes them only in the first one
    return memcmp(a, b, 90) == 0 && b[510] == 0x55 && b[511] == 0xAA ? 1 : 0;
}
