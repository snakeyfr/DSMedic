// DS Medic - the folders of a FAT file system: their entries, long file names,
// and finding a file by its path.
// SPDX-License-Identifier: MIT
#include "dm_fat.h"
#include "fat_parts.h"

#include <ctype.h>
#include <string.h>

bool dm_fat_opendir(dm_fat *v, uint32_t cluster, dm_fat_dir *d)
{
    memset(d, 0, sizeof(*d));
    d->v = v;
    if (cluster == 0)
    {
        if (v->type == DM_FS_FAT32)
            d->cluster = v->root_cluster;
        else
            d->fixed_root = true;
    }
    else
        d->cluster = cluster;
    if (!d->fixed_root && !dm_fat_clus_ok(v, d->cluster))
    {
        d->error = true;
        return false;
    }
    return true;
}

static uint8_t lfn_checksum(const uint8_t *e)
{
    uint8_t sum = 0;
    for (int i = 0; i < 11; i++)
        sum = (uint8_t)(((sum & 1) << 7) + (sum >> 1) + e[i]);
    return sum;
}

void dm_fat_short_name(const uint8_t *e, char *out)
{
    int o = 0;
    uint8_t nt = e[12];
    for (int i = 0; i < 8; i++)
    {
        uint8_t ch = e[i];
        if (i == 0 && ch == 0x05)
            ch = 0xE5;
        if (ch == ' ')
            break;
        if ((nt & 0x08) && ch >= 'A' && ch <= 'Z')
            ch = (uint8_t)(ch + 32);
        out[o++] = (ch >= 0x20 && ch < 0x7F) ? (char)ch : '?';
    }
    if (e[8] != ' ')
    {
        out[o++] = '.';
        for (int i = 8; i < 11; i++)
        {
            uint8_t ch = e[i];
            if (ch == ' ')
                break;
            if ((nt & 0x10) && ch >= 'A' && ch <= 'Z')
                ch = (uint8_t)(ch + 32);
            out[o++] = (ch >= 0x20 && ch < 0x7F) ? (char)ch : '?';
        }
    }
    out[o] = '\0';
}

int dm_fat_readdir(dm_fat_dir *d, dm_fat_dirent *e)
{
    dm_fat *v = d->v;
    for (;;)
    {
        if (d->done)
            return 0;
        if (d->error)
            return -1;
        if (d->index == 16)
        {
            d->index = 0;
            d->sector++;
        }
        if (d->fixed_root)
        {
            if (d->sector >= v->root_sectors)
            {
                d->done = true;
                return 0;
            }
        }
        else if (d->sector == v->sec_per_clus)
        {
            uint32_t n = dm_fat_next(v, d->cluster, v->active_copy);
            if (n == DM_FAT_ERR)
            {
                d->error = true;
                return -1;
            }
            if (dm_fat_is_eoc(n))
            {
                d->done = true;
                return 0;
            }
            // A directory holds at most 65536 entries (2 MB).
            if (!dm_fat_clus_ok(v, n) || ++d->visited > (2u * 1024 * 1024) / v->cluster_bytes + 1)
            {
                d->error = true;
                return -1;
            }
            d->cluster = n;
            d->sector = 0;
        }
        uint32_t lba = d->fixed_root ? v->root_lba + d->sector : dm_fat_clus_lba(v, d->cluster) + d->sector;
        if (!d->buf_valid || d->buf_lba != lba)
        {
            if (!dm_bd_read(v->bd, lba, 1, d->buf))
            {
                v->io_errors++;
                d->error = true;
                return -1;
            }
            d->buf_lba = lba;
            d->buf_valid = true;
        }
        const uint8_t *ent = d->buf + d->index * 32;
        uint16_t ent_off = (uint16_t)(d->index * 32);
        d->index++;

        if (ent[0] == 0x00)
        {
            d->done = true;
            return 0;
        }
        if (ent[0] == 0xE5)
        {
            d->lfn_count = 0;
            continue;
        }
        uint8_t attr = ent[11];
        if ((attr & 0x3F) == DM_ATTR_LFN)
        {
            int seq = ent[0] & 0x1F;
            if (ent[0] & 0x40)
            {
                d->lfn_count = seq;
                d->lfn_csum = ent[13];
                for (size_t i = 0; i < DM_ARRAY_LEN(d->lfn); i++)
                    d->lfn[i] = 0;
            }
            if (seq < 1 || seq > 20 || d->lfn_count == 0 || ent[13] != d->lfn_csum)
            {
                d->lfn_count = 0;
                continue;
            }
            static const uint8_t offs[13] = { 1, 3, 5, 7, 9, 14, 16, 18, 20, 22, 24, 28, 30 };
            int base = (seq - 1) * 13;
            for (int k = 0; k < 13; k++)
                if (base + k < 259)
                    d->lfn[base + k] = dm_rd16le(ent + offs[k]);
            continue;
        }
        if (attr & DM_ATTR_VOLUME)
        {
            d->lfn_count = 0;
            continue;
        }
        memset(e, 0, sizeof(*e));
        dm_fat_short_name(ent, e->short_name);
        e->attr = attr;
        e->cluster = dm_rd16le(ent + 26);
        if (v->type == DM_FS_FAT32)
            e->cluster |= (uint32_t)dm_rd16le(ent + 20) << 16;
        e->size = dm_rd32le(ent + 28);
        e->wtime = dm_rd16le(ent + 22);
        e->wdate = dm_rd16le(ent + 24);
        e->ent_lba = lba;
        e->ent_off = ent_off;
        if (d->lfn_count > 0 && lfn_checksum(ent) == d->lfn_csum)
        {
            size_t o = 0;
            for (int i = 0; i < 259 && o + 1 < sizeof(e->name); i++)
            {
                uint16_t ch = d->lfn[i];
                if (ch == 0x0000 || ch == 0xFFFF)
                    break;
                e->name[o++] = (ch >= 0x20 && ch < 0x7F) ? (char)ch : '?';
            }
            e->name[o] = '\0';
        }
        if (e->name[0] == '\0')
            dm_strlcpy(e->name, e->short_name, sizeof(e->name));
        d->lfn_count = 0;
        return 1;
    }
}

static bool name_eq(const char *a, const char *b, size_t blen)
{
    size_t i = 0;
    for (; i < blen && a[i]; i++)
        if (tolower((unsigned char)a[i]) != tolower((unsigned char)b[i]))
            return false;
    return i == blen && a[i] == '\0';
}

bool dm_fat_lookup(dm_fat *v, const char *path, dm_fat_dirent *out)
{
    uint32_t dir = 0;
    memset(out, 0, sizeof(*out));
    out->attr = DM_ATTR_DIR;
    dm_strlcpy(out->name, "/", sizeof(out->name));
    const char *p = path;
    while (*p)
    {
        while (*p == '/')
            p++;
        if (!*p)
            break;
        const char *end = p;
        while (*end && *end != '/')
            end++;
        size_t len = (size_t)(end - p);
        if (!(out->attr & DM_ATTR_DIR))
            return false;
        dm_fat_dir d;
        if (!dm_fat_opendir(v, dir, &d))
            return false;
        dm_fat_dirent e;
        bool found = false;
        int r;
        while ((r = dm_fat_readdir(&d, &e)) == 1)
        {
            if (name_eq(e.name, p, len) || name_eq(e.short_name, p, len))
            {
                found = true;
                break;
            }
        }
        if (!found)
            return false;
        *out = e;
        dir = e.cluster;
        if ((e.attr & DM_ATTR_DIR) && dir == 0)
            dir = 0; // ".." to root
        p = end;
    }
    return true;
}
