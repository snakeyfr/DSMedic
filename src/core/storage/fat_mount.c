// DS Medic - opens a FAT12, FAT16 or FAT32 file system: checks its boot sector
// and works out where everything is.
// SPDX-License-Identifier: MIT
#include "dm_fat.h"

#include <string.h>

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
    // Only the number of clusters decides (FAT specification, 3.5). If it says
    // FAT16 and the boot sector is one of FAT32, FatFs refuses the volume. It is
    // still read here, so that the report can tell.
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
        v->boot_flags = s[65];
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
        v->boot_flags = s[37];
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

int dm_fat_mount_first(dm_fat *v, const dm_blockdev *bd, const dm_mbr *m, int *index)
{
    // FatFs does it like this too: ff.c, find_volume()
    *index = -1;
    for (int i = 0; i < 4; i++)
    {
        const dm_mbr_part *p = &m->p[i];
        if (!p->type || !p->sectors || p->type == 0xEE || p->type == 0x05 || p->type == 0x0F)
            continue;
        if (dm_fat_mount(v, bd, p->lba, p->sectors) == DM_FAT_OK)
        {
            *index = i;
            return DM_FAT_OK;
        }
        if (*index < 0)
            *index = i;
    }
    if (*index >= 0) // none has FAT: say what is wrong with the first one
        return dm_fat_mount(v, bd, m->p[*index].lba, m->p[*index].sectors);
    memset(v, 0, sizeof(*v));
    return DM_FAT_E_NOFS;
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
    int index;
    return dm_fat_mount_first(v, bd, &m, &index);
}
