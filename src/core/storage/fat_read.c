// DS Medic - reads the files of a FAT file system.
// SPDX-License-Identifier: MIT
#include "dm_fat.h"

#include <string.h>

int32_t dm_fat_read(dm_fat *v, const dm_fat_dirent *f, uint32_t offset, void *buf, uint32_t len)
{
    uint8_t *out = (uint8_t *)buf;
    if (offset >= f->size)
        return 0;
    if (len > f->size - offset)
        len = f->size - offset;
    uint32_t c = f->cluster;
    uint32_t cb = v->cluster_bytes;
    for (uint32_t i = 0; i < offset / cb; i++)
    {
        c = dm_fat_next(v, c, v->active_copy);
        if (!dm_fat_clus_ok(v, c))
            return -1;
    }
    uint32_t pos = offset % cb;
    uint32_t done = 0;
    uint8_t sec[512];
    while (done < len)
    {
        if (!dm_fat_clus_ok(v, c))
            return -1;
        uint32_t sidx = pos / 512, soff = pos % 512;
        uint32_t lba = dm_fat_clus_lba(v, c) + sidx;
        if (soff == 0 && len - done >= 512)
        {
            uint32_t n = DM_MIN((len - done) / 512, v->sec_per_clus - sidx);
            if (!dm_bd_read(v->bd, lba, n, out + done))
            {
                v->io_errors++;
                return -1;
            }
            done += n * 512;
            pos += n * 512;
        }
        else
        {
            if (!dm_bd_read(v->bd, lba, 1, sec))
            {
                v->io_errors++;
                return -1;
            }
            uint32_t n = DM_MIN(512 - soff, len - done);
            memcpy(out + done, sec + soff, n);
            done += n;
            pos += n;
        }
        if (pos >= cb && done < len)
        {
            pos = 0;
            c = dm_fat_next(v, c, v->active_copy);
        }
    }
    return (int32_t)done;
}

void dm_fat_fopen(dm_fat *v, const dm_fat_dirent *e, dm_fat_file *f)
{
    f->v = v;
    f->cluster = e->cluster;
    f->pos = 0;
    f->size = e->size;
    f->error = false;
}

// Reads n sectors. If that fails, it reads one by one, up to the first that cannot be read. Returns how many came.
static uint32_t read_up_to(const dm_blockdev *bd, uint32_t lba, uint32_t n, uint8_t *out)
{
    if (dm_bd_read(bd, lba, n, out))
        return n;
    uint32_t i = 0;
    while (i < n && dm_bd_read(bd, lba + i, 1, out + i * 512))
        i++;
    return i;
}

int32_t dm_fat_fread(dm_fat_file *f, void *buf, uint32_t len)
{
    dm_fat *v = f->v;
    uint8_t *out = (uint8_t *)buf;
    uint8_t sec[512];
    uint32_t done = 0;
    if (f->error)
        return -1;
    if (len > f->size - f->pos)
        len = f->size - f->pos;
    while (done < len)
    {
        uint32_t in_clus = f->pos % v->cluster_bytes;
        if (in_clus == 0 && f->pos > 0)
        {
            uint32_t n = dm_fat_next(v, f->cluster, v->active_copy);
            if (!dm_fat_clus_ok(v, n))
            {
                f->error = true;
                return done ? (int32_t)done : -1;
            }
            f->cluster = n;
        }
        if (!dm_fat_clus_ok(v, f->cluster))
        {
            f->error = true;
            return done ? (int32_t)done : -1;
        }
        uint32_t sidx = in_clus / 512, soff = in_clus % 512;
        uint32_t lba = dm_fat_clus_lba(v, f->cluster) + sidx;
        uint32_t n;
        if (soff == 0 && len - done >= 512)
        {
            const uint32_t want = DM_MIN((len - done) / 512, v->sec_per_clus - sidx);
            n = read_up_to(v->bd, lba, want, out + done) * 512;
            f->error = n < want * 512;
        }
        else
        {
            f->error = !dm_bd_read(v->bd, lba, 1, sec);
            n = f->error ? 0 : DM_MIN(512 - soff, len - done);
            memcpy(out + done, sec + soff, n);
        }
        done += n;
        f->pos += n;
        if (f->error)
        {
            v->io_errors++;
            return done ? (int32_t)done : -1;
        }
    }
    return (int32_t)done;
}
