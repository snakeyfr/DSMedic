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

static int at_end(dm_fat_dir *d)
{
    d->done = true;
    return 0;
}

static int failed(dm_fat_dir *d)
{
    d->error = true;
    return -1;
}

// Goes on in the next cluster of the folder. 1, or 0 at its end, or -1.
static int next_cluster(dm_fat_dir *d)
{
    dm_fat *v = d->v;
    const uint32_t n = dm_fat_next(v, d->cluster, v->active_copy);
    if (dm_fat_is_eoc(n))
        return at_end(d);
    // A folder holds at most 65536 entries (2 MB).
    if (!dm_fat_clus_ok(v, n) || ++d->visited > (2u * 1024 * 1024) / v->cluster_bytes + 1)
        return failed(d);
    d->cluster = n;
    d->sector = 0;
    return 1;
}

// The next 32 bytes of the folder, whatever they are. 1, or 0 at its end, or -1.
static int next_entry(dm_fat_dir *d, const uint8_t **ent)
{
    dm_fat *v = d->v;
    if (d->done || d->error)
        return d->done ? 0 : -1;
    if (d->index == 16)
    {
        d->index = 0;
        d->sector++;
    }
    if (d->fixed_root && d->sector >= v->root_sectors)
        return at_end(d);
    if (!d->fixed_root && d->sector == v->sec_per_clus)
    {
        const int more = next_cluster(d);
        if (more != 1)
            return more;
    }
    const uint32_t lba = (d->fixed_root ? v->root_lba : dm_fat_clus_lba(v, d->cluster)) + d->sector;
    if (!d->buf_valid || d->buf_lba != lba)
    {
        if (!dm_bd_read(v->bd, lba, 1, d->buf))
        {
            v->io_errors++;
            return failed(d);
        }
        d->buf_lba = lba;
        d->buf_valid = true;
    }
    *ent = d->buf + d->index * 32;
    d->index++;
    return (*ent)[0] == 0x00 ? at_end(d) : 1; // from a zero on, nothing was ever used
}

// A long name comes in parts of 13 letters in front of its file, the last part first.
static void long_name_part(dm_fat_dir *d, const uint8_t *ent)
{
    static const uint8_t offs[13] = { 1, 3, 5, 7, 9, 14, 16, 18, 20, 22, 24, 28, 30 };
    const int seq = ent[0] & 0x1F;
    if (ent[0] & 0x40)
    {
        d->lfn_count = seq;
        d->lfn_csum = ent[13];
        memset(d->lfn, 0, sizeof(d->lfn));
    }
    if (seq < 1 || seq > 20 || d->lfn_count == 0 || ent[13] != d->lfn_csum)
    {
        d->lfn_count = 0;
        return;
    }
    const int base = (seq - 1) * 13;
    for (int k = 0; k < 13; k++)
        if (base + k < 259)
            d->lfn[base + k] = dm_rd16le(ent + offs[k]);
}

static void long_name(const dm_fat_dir *d, char *out, size_t cap)
{
    size_t o = 0;
    for (int i = 0; i < 259 && o + 1 < cap; i++)
    {
        const uint16_t ch = d->lfn[i];
        if (ch == 0x0000 || ch == 0xFFFF)
            break;
        out[o++] = (ch >= 0x20 && ch < 0x7F) ? (char)ch : '?';
    }
    out[o] = '\0';
}

// What the folder says about a file. ent is in d->buf.
static void read_entry(const dm_fat_dir *d, const uint8_t *ent, dm_fat_dirent *e)
{
    memset(e, 0, sizeof(*e));
    dm_fat_short_name(ent, e->short_name);
    e->attr = ent[11];
    e->cluster = dm_rd16le(ent + 26);
    if (d->v->type == DM_FS_FAT32)
        e->cluster |= (uint32_t)dm_rd16le(ent + 20) << 16;
    e->size = dm_rd32le(ent + 28);
    e->wtime = dm_rd16le(ent + 22);
    e->wdate = dm_rd16le(ent + 24);
    e->ent_lba = d->buf_lba;
    e->ent_off = (uint16_t)(ent - d->buf);
    if (d->lfn_count > 0 && lfn_checksum(ent) == d->lfn_csum)
        long_name(d, e->name, sizeof(e->name));
    if (e->name[0] == '\0')
        dm_strlcpy(e->name, e->short_name, sizeof(e->name));
}

int dm_fat_readdir(dm_fat_dir *d, dm_fat_dirent *e)
{
    const uint8_t *ent;
    int got;
    while ((got = next_entry(d, &ent)) == 1)
    {
        const bool deleted = ent[0] == 0xE5;
        const uint8_t attr = ent[11];
        if (!deleted && (attr & 0x3F) == DM_ATTR_LFN)
        {
            long_name_part(d, ent);
            continue;
        }
        const bool file = !deleted && !(attr & DM_ATTR_VOLUME);
        if (file)
            read_entry(d, ent, e);
        d->lfn_count = 0; // a long name only counts for what comes right behind it
        if (file)
            return 1;
    }
    return got;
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
        while (dm_fat_readdir(&d, &e) == 1)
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
        dir = e.cluster; // 0 is the root folder, also for its ".."
        p = end;
    }
    return true;
}
