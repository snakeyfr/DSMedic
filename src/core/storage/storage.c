// DS Medic - what is on a memory card: its partitions and its file system, and
// what is wrong with them.
// SPDX-License-Identifier: MIT
#include "storage.h"
#include "lang.h"

#include <string.h>

bool dm_storage_analyze(dm_storage *st, const dm_blockdev *bd, const dm_storage_opts *o)
{
    memset(st, 0, sizeof(*st));
    st->bd = bd;
    st->dev_sectors = bd->num_sectors;
    st->part_index = -1;
    st->backup_ok = -1;
    st->fatdiff = -2;
    uint8_t s[512];
    if (!dm_bd_read(bd, 0, 1, s))
    {
        st->rc = DM_FAT_E_IO;
        return true;
    }
    if (dm_is_vbr(s))
    {
        st->superfloppy = true;
        st->rc = dm_fat_mount(&st->v, bd, 0, bd->num_sectors);
    }
    else
    {
        dm_mbr_parse(s, &st->mbr);
        st->rc = DM_FAT_E_NOFS;
        for (int i = 0; i < 4; i++)
        {
            if (st->mbr.p[i].type == 0xEE)
                st->gpt = true;
            if (st->part_index < 0 && st->mbr.p[i].type && st->mbr.p[i].sectors && st->mbr.p[i].type != 0xEE &&
                st->mbr.p[i].type != 0x05 && st->mbr.p[i].type != 0x0F)
            {
                st->part_index = i;
                st->part_type = st->mbr.p[i].type;
                st->rc = dm_fat_mount(&st->v, bd, st->mbr.p[i].lba, st->mbr.p[i].sectors);
            }
        }
    }
    if (st->rc != DM_FAT_OK)
        return true;
    st->fsi_ok = dm_fat_fsinfo(&st->v, &st->fsi);
    st->dirty_known = dm_fat_dirty_flags(&st->v, &st->clean, &st->no_errors);
    st->backup_ok = dm_fat_backup_boot_ok(&st->v);
    if (o && o->count_free)
    {
        st->usage_ok = dm_fat_count(&st->v, &st->usage, o->cb, o->ctx);
        if (st->usage.cancelled)
            return false;
    }
    if (o && o->compare_fats && st->v.num_fats > 1)
    {
        st->fatdiff = dm_fat_compare_copies(&st->v, 1, o->cb, o->ctx);
        if (st->fatdiff == DM_FATCMP_STOPPED)
            return false;
    }
    if (o && o->chkdsk)
    {
        dm_chk_opts co = { 0 };
        co.cb = o->cb;
        co.ctx = o->ctx;
        st->chk_ran = true;
        if (!dm_fat_check(&st->v, &co, &st->chk))
            return false;
    }
    return true;
}

void dm_storage_describe(const dm_storage *st, dm_section *s)
{
    char a[24];
    if (st->dev_sectors)
    {
        dm_fmt_size(a, sizeof(a), (uint64_t)st->dev_sectors * 512);
        sec_kv(s, ST_NONE, "Card size", "%s (%lu sectors)", a, (unsigned long)st->dev_sectors);
    }
    if (st->superfloppy)
        sec_kv(s, ST_NONE, "Layout", "no partition table");
    else
    {
        sec_kv(s, ST_NONE, "Layout", "MBR, %d {1?partition|partitions}%s", st->mbr.nparts, st->gpt ? " (GPT)" : "");
        for (int i = 0; i < 4; i++)
        {
            const dm_mbr_part *p = &st->mbr.p[i];
            if (!p->type)
                continue;
            dm_fmt_size(a, sizeof(a), (uint64_t)p->sectors * 512);
            char key[16];
            phrase(key, sizeof(key), "Partition %d", i + 1);
            sec_kv(s, ST_NONE, key, "%02X %s @%lu, %s%s", p->type, dm_part_type_name(p->type), (unsigned long)p->lba, a,
                   p->status == 0x80 ? " boot" : "");
        }
    }
    if (st->rc == DM_FAT_OK || st->rc == DM_FAT_E_EXFAT || st->rc == DM_FAT_E_NTFS)
        dm_fat_describe((dm_fat *)&st->v, s);
    if (st->usage_ok)
    {
        dm_fmt_size(a, sizeof(a), (uint64_t)st->usage.free_clusters * st->v.cluster_bytes);
        char b[24];
        dm_fmt_size(b, sizeof(b), (uint64_t)st->usage.used_clusters * st->v.cluster_bytes);
        sec_kv(s, ST_NONE, "Free / used", "%s / %s", a, b);
    }
    if (st->fsi_ok)
        sec_kv(s, ST_NONE, "FSInfo", "%s, free %lu, next %lu", st->fsi.sig_ok ? "valid" : "BAD SIGNATURE",
               (unsigned long)st->fsi.free_count, (unsigned long)st->fsi.next_free);
    if (st->dirty_known)
        sec_kv(s, ST_NONE, "Volume flags", "%s, %s", st->clean ? "clean" : "DIRTY", st->no_errors ? "no errors" : "ERRORS");
}

void dm_storage_report(const dm_storage *st, dm_section *s, dm_target target)
{
    char a[24], b[24];
    if (st->rc == DM_FAT_E_IO)
    {
        sec_fail(s, 60, "Card does not respond (read error at sector 0)");
        return;
    }
    if (st->gpt)
    {
        sec_fail(s, 40, "GPT partition table (not supported by DS homebrew)");
        sec_note(s, "Re-partition the card with an MBR table.");
    }
    if (st->superfloppy)
        sec_info(s, "No partition table (\"superfloppy\") - works, but unusual");
    else if (st->mbr.nparts > 1)
        sec_info(s, "%d partitions; only the first FAT partition is used", st->mbr.nparts);

    if (st->rc == DM_FAT_E_EXFAT)
    {
        sec_fail(s, 45, "Card is formatted as exFAT");
        sec_note(s, "nds-bootstrap and Pico Loader need FAT32.");
        sec_note(s, "Back up and reformat as FAT32 (32 KB clusters).");
        return;
    }
    if (st->rc == DM_FAT_E_NTFS)
    {
        sec_fail(s, 50, "Card is formatted as NTFS (unsupported)");
        return;
    }
    if (st->rc != DM_FAT_OK)
    {
        sec_fail(s, 50, "No readable FAT file system found (error %d)", st->rc);
        return;
    }
    const dm_fat *v = &st->v;
    if (v->type == DM_FS_FAT32)
        sec_pass(s, "File system is FAT32");
    else if (v->type == DM_FS_FAT16)
    {
        if (target == DM_TARGET_TWL)
            sec_warn(s, 8, "FAT16 - nds-bootstrap needs FAT32 for best results");
        else
            sec_warn(s, 5, "File system is FAT16 (FAT32 recommended)");
    }
    else
        sec_warn(s, 10, "File system is FAT12 (very small card?)");
    if (v->type_mismatch)
    {
        sec_warn(s, 10, "FAT32 volume with only %lu clusters", (unsigned long)v->num_clusters);
        sec_note(s, "Some drivers (FatFs) will misread it as FAT16.");
    }

    // Partition type byte vs file system
    if (!st->superfloppy)
    {
        uint8_t t = st->part_type;
        bool fat32t = t == 0x0B || t == 0x0C;
        bool fat16t = t == 0x04 || t == 0x06 || t == 0x0E;
        bool ok = (v->type == DM_FS_FAT32 && fat32t) || (v->type == DM_FS_FAT16 && fat16t) ||
                  (v->type == DM_FS_FAT12 && (t == 0x01 || fat16t));
        if (!ok)
            sec_warn(s, 3, "Partition type %02X does not match %s", t, dm_fs_name(v->type));
        const dm_mbr_part *p = &st->mbr.p[st->part_index];
        if (st->dev_sectors && (uint64_t)p->lba + p->sectors > st->dev_sectors)
            sec_fail(s, 30, "Partition extends past the end of the card");
        uint32_t lba = p->lba;
        if (lba % 8192 == 0)
            sec_pass(s, "Partition aligned to 4 MB (sector %lu)", (unsigned long)lba);
        else if (lba % 2048 == 0)
            sec_pass(s, "Partition aligned to 1 MB (sector %lu)", (unsigned long)lba);
        else
            sec_warn(s, 3, "Partition not aligned (sector %lu) - slower writes", (unsigned long)lba);
        if (v->total_sectors > p->sectors)
            sec_fail(s, 30, "File system is larger than its partition");
        if (st->dev_sectors && (uint64_t)p->sectors * 10 < (uint64_t)st->dev_sectors * 7)
        {
            dm_fmt_size(a, sizeof(a), (uint64_t)p->sectors * 512);
            dm_fmt_size(b, sizeof(b), (uint64_t)st->dev_sectors * 512);
            sec_info(s, "Partition uses only %s of %s", a, b);
        }
    }
    if ((v->data_lba % v->sec_per_clus) != 0)
        sec_info(s, "Clusters are not aligned to their size");

    // Cluster size
    dm_fmt_size(a, sizeof(a), v->cluster_bytes);
    if (target == DM_TARGET_TWL)
    {
        if (v->cluster_bytes == 32768)
            sec_pass(s, "Cluster size 32 KB (recommended)");
        else if (v->cluster_bytes > 32768)
            sec_info(s, "Cluster size %s (32 KB recommended)", a);
        else
        {
            sec_warn(s, 5, "Cluster size %s - 32 KB recommended", a);
            sec_note(s, "Smaller clusters slow nds-bootstrap down.");
        }
    }
    else if (v->cluster_bytes < 4096)
        sec_warn(s, 3, "Small cluster size %s (slow)", a);
    else
        sec_pass(s, "Cluster size %s", a);

    // Health flags
    if (st->dirty_known)
    {
        if (!st->clean)
        {
            sec_warn(s, 8, "Card was not safely removed (dirty flag)");
            sec_note(s, "Run a disk check on a PC (chkdsk / fsck).");
        }
        if (!st->no_errors)
            sec_warn(s, 12, "The OS recorded disk I/O errors on this card");
        if (st->clean && st->no_errors)
            sec_pass(s, "Volume flags: clean, no recorded errors");
    }
    if (v->type == DM_FS_FAT32)
    {
        if (!st->fsi_ok)
            sec_warn(s, 3, "FSInfo sector missing");
        else if (!st->fsi.sig_ok)
            sec_warn(s, 5, "FSInfo sector damaged (bad signature)");
        else if (st->usage_ok && st->fsi.free_count != 0xFFFFFFFFu && st->fsi.free_count != st->usage.free_clusters)
            sec_info(s, "FSInfo free count is stale (harmless)");
        if (st->backup_ok == 0)
            sec_warn(s, 5, "Backup boot sector differs from the primary");
        else if (st->backup_ok == 1)
            sec_pass(s, "Backup boot sector matches");
    }
    if (st->fatdiff > 0)
        sec_warn(s, 10, "FAT copies differ in %ld {1?sector|sectors}", (long)st->fatdiff);
    else if (st->fatdiff == 0)
        sec_pass(s, "FAT copies are identical");
    if (v->io_errors)
        sec_fail(s, 20, "%lu read {1?error|errors} while scanning", (unsigned long)v->io_errors);

    if (st->usage_ok)
    {
        uint64_t freeb = (uint64_t)st->usage.free_clusters * v->cluster_bytes;
        uint64_t total = (uint64_t)v->num_clusters * v->cluster_bytes;
        dm_fmt_size(a, sizeof(a), freeb);
        dm_fmt_size(b, sizeof(b), total);
        int pct = total ? (int)(freeb * 100 / total) : 0;
        // "Almost full" needs both: little space left in absolute terms (a
        // game or save no longer fits) and most of the card used, so small
        // cards that are mostly empty are not flagged.
        if (freeb < 64ull * 1024 * 1024 && pct < 25)
            sec_warn(s, 8, "Almost full: %s free of %s", a, b);
        else if (pct < 5)
            sec_warn(s, 4, "Low space: %s free of %s (%d%%)", a, b, pct);
        else
            sec_pass(s, "%s free of %s (%d%%)", a, b, pct);
        sec_bar(s, ST_NONE, 100 - pct, "Space used");
        if (st->usage.bad_clusters)
            sec_warn(s, 10, "%lu {1?cluster|clusters} marked bad", (unsigned long)st->usage.bad_clusters);
    }
    if (st->chk_ran)
    {
        sec_head(s, "File system consistency");
        dm_chk_report(&st->chk, s, false);
    }
}
