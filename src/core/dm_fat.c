// DS Medic - read-only MBR/FAT reader and consistency checker.
// SPDX-License-Identifier: MIT
#include "dm_fat.h"
#include "lang.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>

bool dm_mbr_parse(const uint8_t s[512], dm_mbr *m)
{
    memset(m, 0, sizeof(*m));
    m->sig_ok = s[510] == 0x55 && s[511] == 0xAA;
    m->disk_sig = dm_rd32le(s + 0x1B8);
    for (int i = 0; i < 4; i++)
    {
        const uint8_t *e = s + 0x1BE + i * 16;
        dm_mbr_part *p = &m->p[i];
        p->status = e[0];
        memcpy(p->chs_start, e + 1, 3);
        p->type = e[4];
        memcpy(p->chs_end, e + 5, 3);
        p->lba = dm_rd32le(e + 8);
        p->sectors = dm_rd32le(e + 12);
        if (p->type != 0 && p->sectors != 0)
            m->nparts++;
    }
    return m->sig_ok;
}

const char *dm_part_type_name(uint8_t t)
{
    switch (t)
    {
        case 0x00:
            return N_("empty");
        case 0x01:
            return "FAT12";
        case 0x04:
            return "FAT16 <32MB";
        case 0x05:
        case 0x0F:
            return N_("extended");
        case 0x06:
            return "FAT16";
        case 0x07:
            return "NTFS/exFAT";
        case 0x0B:
            return "FAT32 (CHS)";
        case 0x0C:
            return "FAT32 (LBA)";
        case 0x0E:
            return "FAT16 (LBA)";
        case 0x83:
            return "Linux";
        case 0xEE:
            return "GPT protective";
        default:
            return N_("other");
    }
}

static bool bpb_plausible(const uint8_t *s)
{
    uint16_t bps = dm_rd16le(s + 11);
    uint8_t spc = s[13];
    return (s[0] == 0xEB || s[0] == 0xE9) && (bps == 512 || bps == 1024 || bps == 2048 || bps == 4096) && spc != 0 &&
           (spc & (spc - 1)) == 0 && dm_rd16le(s + 14) != 0 && s[16] >= 1 && s[16] <= 4;
}

bool dm_is_vbr(const uint8_t s[512])
{
    if (memcmp(s + 3, "EXFAT   ", 8) == 0 || memcmp(s + 3, "NTFS    ", 8) == 0)
        return true;
    return bpb_plausible(s);
}

const char *dm_fs_name(dm_fs_type t)
{
    switch (t)
    {
        case DM_FS_FAT12:
            return "FAT12";
        case DM_FS_FAT16:
            return "FAT16";
        case DM_FS_FAT32:
            return "FAT32";
        case DM_FS_EXFAT:
            return "exFAT";
        case DM_FS_NTFS:
            return "NTFS";
        default:
            return "unknown";
    }
}

static void copy_field(char *dst, const uint8_t *src, size_t n)
{
    size_t len = n;
    for (size_t i = 0; i < n; i++)
        dst[i] = (src[i] >= 0x20 && src[i] < 0x7F) ? (char)src[i] : '?';
    while (len > 0 && dst[len - 1] == ' ')
        len--;
    dst[len] = '\0';
}

int dm_fat_mount(dm_fat *v, const dm_blockdev *bd, uint32_t lba, uint32_t nsec)
{
    uint8_t s[512];
    memset(v, 0, sizeof(*v));
    v->bd = bd;
    v->part_lba = lba;
    v->part_sectors = nsec;
    if (!dm_bd_read(bd, lba, 1, s))
    {
        v->io_errors++;
        return DM_FAT_E_IO;
    }
    v->vbr_sig_ok = s[510] == 0x55 && s[511] == 0xAA;
    copy_field(v->oem, s + 3, 8);
    if (memcmp(s + 3, "EXFAT   ", 8) == 0)
    {
        v->type = DM_FS_EXFAT;
        return DM_FAT_E_EXFAT;
    }
    if (memcmp(s + 3, "NTFS    ", 8) == 0)
    {
        v->type = DM_FS_NTFS;
        return DM_FAT_E_NTFS;
    }
    if (!bpb_plausible(s))
        return DM_FAT_E_NOFS;

    v->bytes_per_sector = dm_rd16le(s + 11);
    v->sec_per_clus = s[13];
    v->reserved = dm_rd16le(s + 14);
    v->num_fats = s[16];
    v->root_entries = dm_rd16le(s + 17);
    uint16_t tot16 = dm_rd16le(s + 19);
    v->media = s[21];
    uint16_t fsz16 = dm_rd16le(s + 22);
    v->sec_per_track = dm_rd16le(s + 24);
    v->heads = dm_rd16le(s + 26);
    v->hidden = dm_rd32le(s + 28);
    uint32_t tot32 = dm_rd32le(s + 32);
    if (v->bytes_per_sector != 512)
        return DM_FAT_E_BPB; // SD cards and the DSi NAND always use 512
    v->fat_size = fsz16 ? fsz16 : dm_rd32le(s + 36);
    v->total_sectors = tot16 ? tot16 : tot32;
    if (v->fat_size == 0 || v->total_sectors == 0)
        return DM_FAT_E_BPB;
    v->root_sectors = ((uint32_t)v->root_entries * 32 + 511) / 512;
    uint32_t first_data = v->reserved + v->num_fats * v->fat_size + v->root_sectors;
    if (first_data >= v->total_sectors)
        return DM_FAT_E_BPB;
    v->num_clusters = (v->total_sectors - first_data) / v->sec_per_clus;
    dm_fs_type by_count;
    if (v->num_clusters < 4085)
        by_count = DM_FS_FAT12;
    else if (v->num_clusters < 65525)
        by_count = DM_FS_FAT16;
    else
        by_count = DM_FS_FAT32;
    // A FAT32-style BPB (16-bit FAT size 0, no fixed root) means FAT32 even
    // if the cluster count says otherwise; spec-following drivers such as
    // FatFs then pick the wrong type, which is worth reporting.
    if (fsz16 == 0 && v->root_entries == 0)
        v->type = DM_FS_FAT32;
    else
        v->type = by_count == DM_FS_FAT32 ? DM_FS_FAT16 : by_count;
    v->type_mismatch = v->type != by_count;

    if (v->type == DM_FS_FAT32)
    {
        v->ext_flags = dm_rd16le(s + 40);
        v->root_cluster = dm_rd32le(s + 44);
        v->fsinfo_sector = dm_rd16le(s + 48);
        v->backup_boot = dm_rd16le(s + 50);
        v->boot_sig = s[66];
        v->vol_id = dm_rd32le(s + 67);
        if (v->boot_sig == 0x29)
        {
            copy_field(v->label, s + 71, 11);
            copy_field(v->fstype, s + 82, 8);
        }
        if (v->root_cluster < 2 || v->root_cluster >= v->num_clusters + 2)
            return DM_FAT_E_BPB;
    }
    else
    {
        v->boot_sig = s[38];
        v->vol_id = dm_rd32le(s + 39);
        if (v->boot_sig == 0x29)
        {
            copy_field(v->label, s + 43, 11);
            copy_field(v->fstype, s + 54, 8);
        }
        if (v->root_entries == 0)
            return DM_FAT_E_BPB;
    }
    // The FAT must be able to describe every cluster.
    uint64_t fat_bits = (uint64_t)v->fat_size * 512 * 8;
    uint32_t ebits = v->type == DM_FS_FAT12 ? 12 : (v->type == DM_FS_FAT16 ? 16 : 32);
    if (fat_bits / ebits < (uint64_t)v->num_clusters + 2)
        return DM_FAT_E_BPB;

    v->fat_lba = lba + v->reserved;
    v->root_lba = v->fat_lba + v->num_fats * v->fat_size;
    v->data_lba = v->root_lba + v->root_sectors;
    v->cluster_bytes = (uint32_t)v->sec_per_clus * 512;
    return DM_FAT_OK;
}

int dm_fat_mount_auto(dm_fat *v, const dm_blockdev *bd, dm_mbr *mbr_out)
{
    uint8_t s[512];
    dm_mbr m;
    memset(&m, 0, sizeof(m));
    if (!dm_bd_read(bd, 0, 1, s))
    {
        memset(v, 0, sizeof(*v));
        v->io_errors = 1;
        if (mbr_out)
            *mbr_out = m;
        return DM_FAT_E_IO;
    }
    if (dm_is_vbr(s))
    {
        if (mbr_out)
            *mbr_out = m; // no partition table ("superfloppy")
        return dm_fat_mount(v, bd, 0, bd->num_sectors);
    }
    dm_mbr_parse(s, &m);
    if (mbr_out)
        *mbr_out = m;
    for (int i = 0; i < 4; i++)
    {
        if (m.p[i].type == 0 || m.p[i].sectors == 0)
            continue;
        return dm_fat_mount(v, bd, m.p[i].lba, m.p[i].sectors);
    }
    memset(v, 0, sizeof(*v));
    return DM_FAT_E_NOFS;
}

// --- FAT access ----------------------------------------------------------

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

static uint32_t fat_raw(dm_fat *v, uint32_t c, int copy)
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
    uint32_t r = fat_raw(v, c, copy);
    if (r == DM_FAT_ERR)
        return r;
    if (v->type == DM_FS_FAT32)
        return r & 0x0FFFFFFF;
    uint32_t top = v->type == DM_FS_FAT16 ? 0xFFF0 : 0xFF0;
    if (r >= top)
        return 0x0FFFFFF0u | (r & 0xF); // reserved, bad (7) or EOC (8-F)
    return r;
}

#define clus_ok dm_fat_clus_ok
#define clus_lba dm_fat_clus_lba

// --- directories ---------------------------------------------------------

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
    if (!d->fixed_root && !clus_ok(v, d->cluster))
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

static void short_name(const uint8_t *e, char *out)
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
            if (!clus_ok(v, n) || ++d->visited > (2u * 1024 * 1024) / v->cluster_bytes + 1)
            {
                d->error = true;
                return -1;
            }
            d->cluster = n;
            d->sector = 0;
        }
        uint32_t lba = d->fixed_root ? v->root_lba + d->sector : clus_lba(v, d->cluster) + d->sector;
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
        short_name(ent, e->short_name);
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
        if (!clus_ok(v, c))
            return -1;
    }
    uint32_t pos = offset % cb;
    uint32_t done = 0;
    uint8_t sec[512];
    while (done < len)
    {
        if (!clus_ok(v, c))
            return -1;
        uint32_t sidx = pos / 512, soff = pos % 512;
        uint32_t lba = clus_lba(v, c) + sidx;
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
            if (!clus_ok(v, n))
            {
                f->error = true;
                return done ? (int32_t)done : -1;
            }
            f->cluster = n;
        }
        if (!clus_ok(v, f->cluster))
        {
            f->error = true;
            return done ? (int32_t)done : -1;
        }
        uint32_t sidx = in_clus / 512, soff = in_clus % 512;
        uint32_t lba = clus_lba(v, f->cluster) + sidx;
        uint32_t n;
        if (soff == 0 && len - done >= 512)
        {
            n = DM_MIN((len - done) / 512, v->sec_per_clus - sidx);
            if (!dm_bd_read(v->bd, lba, n, out + done))
            {
                v->io_errors++;
                f->error = true;
                return -1;
            }
            n *= 512;
        }
        else
        {
            if (!dm_bd_read(v->bd, lba, 1, sec))
            {
                v->io_errors++;
                f->error = true;
                return -1;
            }
            n = DM_MIN(512 - soff, len - done);
            memcpy(out + done, sec + soff, n);
        }
        done += n;
        f->pos += n;
    }
    return (int32_t)done;
}

// --- statistics ----------------------------------------------------------

bool dm_fat_count(dm_fat *v, dm_fat_usage *u, dm_progress_fn cb, void *ctx)
{
    memset(u, 0, sizeof(*u));
    uint32_t last = v->num_clusters + 2;
    for (uint32_t c = 2; c < last; c++)
    {
        uint32_t n = dm_fat_next(v, c, v->active_copy);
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

bool dm_fat_dirty_flags(dm_fat *v, bool *clean, bool *no_errors)
{
    if (v->type == DM_FS_FAT12)
        return false;
    uint32_t r = fat_raw(v, 1, 0);
    if (r == DM_FAT_ERR)
        return false;
    if (v->type == DM_FS_FAT32)
    {
        *clean = (r & 0x08000000u) != 0;
        *no_errors = (r & 0x04000000u) != 0;
    }
    else
    {
        *clean = (r & 0x8000u) != 0;
        *no_errors = (r & 0x4000u) != 0;
    }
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
    return memcmp(a, b, 90) == 0 && b[510] == 0x55 && b[511] == 0xAA ? 1 : 0;
}

// --- consistency check ---------------------------------------------------

typedef struct
{
    uint32_t cluster;
    uint16_t depth;
    char name[22];
} chk_dir;

static inline bool bm_test_set(uint8_t *bm, uint32_t c)
{
    uint8_t m = (uint8_t)(1u << (c & 7));
    bool was = (bm[c >> 3] & m) != 0;
    bm[c >> 3] |= m;
    return was;
}

static void problem(dm_chk_result *r, const char *dir, const char *name, const char *what)
{
    if (r->first_problem[0] == '\0')
        phrase(r->first_problem, sizeof(r->first_problem), "%s/%s: %s", dir, name, what);
}

static bool bad_name_char(uint8_t c)
{
    return c < 0x20 || strchr("\"*+,/:;<=>?[\\]|", c) != NULL;
}

// Walks a cluster chain, marking clusters. Returns the chain length.
static uint32_t walk_chain(dm_fat *v, uint8_t *bm, uint32_t start, dm_chk_result *r, const char *dir,
                           const char *name, bool *broken)
{
    uint32_t c = start, len = 0;
    *broken = false;
    while (true)
    {
        if (!clus_ok(v, c))
        {
            r->bad_chains++;
            problem(r, dir, name, "chain leaves the volume");
            *broken = true;
            break;
        }
        if (bm && bm_test_set(bm, c))
        {
            r->cross_links++;
            problem(r, dir, name, "cross-linked cluster");
            *broken = true;
            break;
        }
        len++;
        if (len > v->num_clusters)
        {
            r->loops++;
            problem(r, dir, name, "cluster chain loops");
            *broken = true;
            break;
        }
        uint32_t n = dm_fat_next(v, c, v->active_copy);
        if (n == DM_FAT_ERR)
        {
            r->dir_errors++;
            *broken = true;
            break;
        }
        if (dm_fat_is_eoc(n))
            break;
        if (n == 0)
        {
            r->bad_chains++;
            problem(r, dir, name, "chain runs into a free cluster");
            *broken = true;
            break;
        }
        if (n == DM_FAT_BAD || (n >= 0x0FFFFFF0u && n <= 0x0FFFFFF6u) || n == 1)
        {
            r->bad_chains++;
            problem(r, dir, name, "chain hits a bad/reserved cluster");
            *broken = true;
            break;
        }
        c = n;
    }
    return len;
}

bool dm_fat_check(dm_fat *v, const dm_chk_opts *o, dm_chk_result *r)
{
    memset(r, 0, sizeof(*r));
    uint32_t max_dirs = (o && o->max_dirs) ? o->max_dirs : 8192;
    uint32_t max_entries = (o && o->max_entries) ? o->max_entries : 200000;
    uint32_t max_bitmap = (o && o->max_bitmap) ? o->max_bitmap : 1024 * 1024;
    dm_progress_fn cb = o ? o->cb : NULL;
    void *ctx = o ? o->ctx : NULL;

    uint32_t nbits = v->num_clusters + 2;
    uint32_t bm_bytes = (nbits + 7) / 8;
    uint8_t *bm = NULL;
    if (bm_bytes <= max_bitmap)
        bm = (uint8_t *)calloc(1, bm_bytes);
    r->lost_checked = bm != NULL;

    uint32_t qcap = 64, qlen = 0, qpos = 0;
    chk_dir *q = (chk_dir *)malloc(qcap * sizeof(chk_dir));
    if (!q)
    {
        free(bm);
        return false;
    }
    q[qlen].cluster = 0;
    q[qlen].depth = 0;
    q[qlen].name[0] = '\0';
    qlen++;
    if (v->type == DM_FS_FAT32)
    {
        bool broken;
        walk_chain(v, bm, v->root_cluster, r, "", "(root)", &broken);
    }

    uint32_t entries = 0;
    dm_fat_dir *d = (dm_fat_dir *)malloc(sizeof(dm_fat_dir));
    if (!d)
    {
        free(q);
        free(bm);
        return false;
    }
    while (qpos < qlen)
    {
        chk_dir cur = q[qpos++];
        if (cur.depth > r->max_depth)
            r->max_depth = cur.depth;
        if (cb && !cb(ctx, (int)(qpos * 90 / (qlen + 1)), "Checking folders"))
        {
            r->cancelled = true;
            break;
        }
        if (!dm_fat_opendir(v, cur.cluster, d))
        {
            r->dir_errors++;
            continue;
        }
        dm_fat_dirent e;
        int rr;
        int pos = 0;
        while ((rr = dm_fat_readdir(d, &e)) == 1)
        {
            pos++;
            if (++entries > max_entries)
            {
                r->truncated = true;
                break;
            }
            if (strcmp(e.short_name, ".") == 0 || strcmp(e.short_name, "..") == 0)
            {
                // "." and ".." are only valid as the first two entries of a subfolder
                bool dot = e.short_name[1] == '\0';
                bool ok_pos = cur.cluster != 0 && ((dot && pos == 1) || (!dot && pos == 2));
                if (!ok_pos)
                {
                    r->bad_entries++;
                    problem(r, cur.name, e.short_name, "misplaced dot entry");
                }
                else if (dot && e.cluster != cur.cluster)
                {
                    r->bad_entries++;
                    problem(r, cur.name, ".", "'.' points elsewhere");
                }
                continue;
            }
            bool badname = false;
            for (const char *c = e.short_name; *c; c++)
                if (*c != '.' && bad_name_char((uint8_t)*c))
                    badname = true;
            if (badname || e.short_name[0] == '\0')
            {
                r->bad_entries++;
                problem(r, cur.name, e.short_name, "invalid file name");
            }
            if (e.cluster != 0 && !clus_ok(v, e.cluster))
            {
                r->bad_entries++;
                problem(r, cur.name, e.name, "start cluster out of range");
                continue;
            }
            bool broken;
            if (e.attr & DM_ATTR_DIR)
            {
                r->dirs++;
                if (e.cluster == 0)
                {
                    r->bad_entries++;
                    problem(r, cur.name, e.name, "folder without clusters");
                    continue;
                }
                walk_chain(v, bm, e.cluster, r, cur.name, e.name, &broken);
                if (broken)
                    continue;
                if (qlen >= max_dirs)
                {
                    r->truncated = true;
                    continue;
                }
                if (qlen == qcap)
                {
                    uint32_t ncap = qcap * 2;
                    chk_dir *nq = (chk_dir *)realloc(q, ncap * sizeof(chk_dir));
                    if (!nq)
                    {
                        r->truncated = true;
                        continue;
                    }
                    q = nq;
                    qcap = ncap;
                }
                q[qlen].cluster = e.cluster;
                q[qlen].depth = (uint16_t)(cur.depth + 1);
                dm_strlcpy(q[qlen].name, e.name, sizeof(q[qlen].name));
                qlen++;
            }
            else
            {
                r->files++;
                uint32_t need = (uint32_t)(((uint64_t)e.size + v->cluster_bytes - 1) / v->cluster_bytes);
                if (e.cluster == 0)
                {
                    if (e.size != 0)
                    {
                        r->bad_entries++;
                        problem(r, cur.name, e.name, "has a size but no data");
                    }
                    continue;
                }
                uint32_t len = walk_chain(v, bm, e.cluster, r, cur.name, e.name, &broken);
                if (len < need)
                {
                    r->size_mismatch++;
                    problem(r, cur.name, e.name, "file is shorter than its size");
                }
                else if (len > need && !broken)
                    r->size_overalloc++;
            }
        }
        if (rr < 0)
        {
            r->dir_errors++;
            problem(r, cur.name, "", "folder unreadable or chain broken");
        }
        if (r->truncated && entries > max_entries)
            break;
    }
    free(d);
    free(q);

    // Lost clusters: allocated in the FAT but not referenced by any entry.
    if (bm && !r->cancelled && !r->truncated)
    {
        uint8_t *tgt = (uint8_t *)calloc(1, bm_bytes);
        for (uint32_t c = 2; c < nbits; c++)
        {
            uint32_t n = dm_fat_next(v, c, v->active_copy);
            if (n == DM_FAT_ERR)
                break;
            if (n == DM_FAT_BAD)
            {
                r->bad_clusters++;
                continue;
            }
            if (n == 0 || n == 1 || (n >= 0x0FFFFFF0u && n <= 0x0FFFFFF6u))
                continue;
            if (!(bm[c >> 3] & (1u << (c & 7))))
            {
                r->lost_clusters++;
                if (tgt && clus_ok(v, n))
                    tgt[n >> 3] |= (uint8_t)(1u << (n & 7));
            }
            if (cb && (c & 0x3FFF) == 0 && !cb(ctx, 90 + (int)((uint64_t)c * 10 / nbits), "Looking for lost clusters"))
            {
                r->cancelled = true;
                break;
            }
        }
        if (tgt && r->lost_clusters && !r->cancelled)
        {
            for (uint32_t c = 2; c < nbits; c++)
            {
                if ((bm[c >> 3] & (1u << (c & 7))) || (tgt[c >> 3] & (1u << (c & 7))))
                    continue;
                uint32_t n = dm_fat_next(v, c, v->active_copy);
                if (n != 0 && n != 1 && n != DM_FAT_BAD && n != DM_FAT_ERR && !(n >= 0x0FFFFFF0u && n <= 0x0FFFFFF6u))
                    r->lost_chains++;
            }
        }
        free(tgt);
    }
    else if (!r->cancelled && !r->truncated)
    {
        dm_fat_usage u;
        if (dm_fat_count(v, &u, NULL, NULL))
            r->bad_clusters = u.bad_clusters;
    }
    if (o && o->keep_refmap)
    {
        *o->keep_refmap = NULL;
        if (bm && !r->cancelled && !r->truncated)
        {
            *o->keep_refmap = bm;
            bm = NULL;
        }
    }
    free(bm);
    if (cb)
        cb(ctx, 100, "Done");
    return !r->cancelled;
}

void dm_fat_describe(dm_fat *v, dm_section *s)
{
    char a[24], b[24];
    sec_kv(s, ST_NONE, "File system", "%s%s%s", dm_fs_name(v->type), v->fstype[0] ? " / " : "", v->fstype);
    if (v->type == DM_FS_EXFAT || v->type == DM_FS_NTFS || v->type == DM_FS_NONE)
        return;
    sec_kv(s, ST_NONE, "Label", "%s", v->label[0] ? v->label : "(none)");
    sec_kv(s, ST_NONE, "OEM name", "%s", v->oem);
    sec_kv(s, ST_NONE, "Volume ID", "%04X-%04X", (unsigned)(v->vol_id >> 16), (unsigned)(v->vol_id & 0xFFFF));
    dm_fmt_size(a, sizeof(a), (uint64_t)v->total_sectors * 512);
    sec_kv(s, ST_NONE, "Volume size", "%s (%lu sectors)", a, (unsigned long)v->total_sectors);
    dm_fmt_size(b, sizeof(b), v->cluster_bytes);
    sec_kv(s, ST_NONE, "Cluster size", "%s (%u sectors)", b, v->sec_per_clus);
    sec_kv(s, ST_NONE, "Clusters", "%lu", (unsigned long)v->num_clusters);
    sec_kv(s, ST_NONE, "FAT copies", "%u x %lu sectors", v->num_fats, (unsigned long)v->fat_size);
    sec_kv(s, ST_NONE, "Reserved", "%u sectors", v->reserved);
    if (v->type == DM_FS_FAT32)
        sec_kv(s, ST_NONE, "Root cluster", "%lu", (unsigned long)v->root_cluster);
    else
        sec_kv(s, ST_NONE, "Root entries", "%u", v->root_entries);
    sec_kv(s, ST_NONE, "Starts at", "sector %lu (data at %lu)", (unsigned long)v->part_lba, (unsigned long)v->data_lba);
    sec_kv(s, ST_NONE, "Media byte", "%02X, %u heads, %u sec/track", v->media, v->heads, v->sec_per_track);
}

void dm_chk_report(const dm_chk_result *r, dm_section *s, bool critical)
{
    int k = critical ? 2 : 1;
    sec_kv(s, ST_NONE, "Scanned", "%lu files, %lu folders (depth %lu)", (unsigned long)r->files, (unsigned long)r->dirs,
           (unsigned long)r->max_depth);
    if (r->cancelled)
    {
        sec_skip(s, "File system check cancelled");
        return;
    }
    bool any = false;
    if (r->dir_errors)
    {
        any = true;
        sec_fail(s, 15 * k, "%lu {1?folder|folders} unreadable", (unsigned long)r->dir_errors);
    }
    if (r->cross_links)
    {
        any = true;
        sec_fail(s, 15 * k, "%lu cross-linked {1?chain|chains}", (unsigned long)r->cross_links);
    }
    if (r->loops)
    {
        any = true;
        sec_fail(s, 15 * k, "%lu looping {1?chain|chains}", (unsigned long)r->loops);
    }
    if (r->bad_chains)
    {
        any = true;
        sec_fail(s, 12 * k, "%lu broken cluster {1?chain|chains}", (unsigned long)r->bad_chains);
    }
    if (r->size_mismatch)
    {
        any = true;
        sec_fail(s, 10 * k, "%lu {1?file is shorter than its|files are shorter than their} size", (unsigned long)r->size_mismatch);
    }
    if (r->bad_entries)
    {
        any = true;
        sec_warn(s, 5 * k, "%lu invalid directory {1?entry|entries}", (unsigned long)r->bad_entries);
    }
    if (r->lost_clusters)
    {
        any = true;
        sec_warn(s, 3 * k, "%lu lost {1?cluster|clusters} in %lu {2?chain|chains}", (unsigned long)r->lost_clusters,
                 (unsigned long)r->lost_chains);
        sec_note(s, "Usually left behind by a crash or power loss.");
    }
    if (r->bad_clusters)
    {
        any = true;
        sec_warn(s, 5 * k, "%lu {1?cluster|clusters} marked bad", (unsigned long)r->bad_clusters);
    }
    if (r->size_overalloc)
        sec_info(s, "%lu {1?file has|files have} extra clusters allocated", (unsigned long)r->size_overalloc);
    if (r->truncated)
        sec_info(s, "Scan limit reached; part of the volume skipped");
    if (!r->lost_checked)
        sec_info(s, "Lost-cluster scan skipped (volume too large)");
    if (r->first_problem[0])
        sec_note(s, "First: %s", r->first_problem);
    if (!any)
        sec_pass(s, "File system structure is consistent");
}
