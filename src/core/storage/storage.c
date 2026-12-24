// DS Medic - what is on a memory card: its partitions and its file system, and
// what is wrong with them.
//
// What counts as wrong comes from:
//   "Microsoft FAT Specification" (2005), as given to the SD Association:
//     https://academy.cba.mit.edu/classes/networking_communications/SD/FAT.pdf
//   what fsck.fat checks: https://github.com/dosfstools/dosfstools
//   what homebrew can read: FatFs with the settings of libnds and of Pico
//     Loader (ffconf.h: no exFAT, no GPT), and libfat
//   how to format a card: https://dsi.cfw.guide/sd-card-setup.html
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
        for (int i = 0; i < 4; i++)
            st->gpt |= st->mbr.p[i].type == 0xEE;
        st->rc = dm_fat_mount_first(&st->v, bd, &st->mbr, &st->part_index);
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
        dm_fat_check(&st->v, &co, &st->chk);
        if (st->chk.cancelled)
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

static void partition_report(const dm_storage *st, dm_section *s)
{
    const dm_fat *v = &st->v;
    const dm_mbr_part *p = &st->mbr.p[st->part_index];
    uint8_t t = p->type;
    bool fat32t = t == 0x0B || t == 0x0C, fat16t = t == 0x04 || t == 0x06 || t == 0x0E;
    // only a label: FatFs does not look at it, and libfat only wants it not to be 0
    if (v->type == DM_FS_FAT32 ? !fat32t : !fat16t && t != 0x01)
        sec_info(s, "The partition table calls it type %02X, not %s (harmless)", t, dm_fs_name(v->type));
    if (v->total_sectors > p->sectors)
        sec_warn(s, "The file system is larger than its partition");
    if (st->dev_sectors && (uint64_t)p->sectors * 10 < (uint64_t)st->dev_sectors * 7)
    {
        char a[24], b[24];
        dm_fmt_size(a, sizeof(a), (uint64_t)p->sectors * 512);
        dm_fmt_size(b, sizeof(b), (uint64_t)st->dev_sectors * 512);
        sec_info(s, "The partition uses only %s of %s", a, b);
    }
}

// What the file system has noted down about itself.
static void marks_report(const dm_storage *st, dm_section *s)
{
    const dm_fat *v = &st->v;
    if (st->dirty_known)
    {
        if (!st->clean)
        {
            sec_warn(s, "The card was not safely removed (dirty flag)");
            sec_note(s, "Check it on a PC: chkdsk (Windows), First Aid (Mac) or fsck (Linux).");
        }
        if (!st->no_errors)
        {
            sec_warn(s, "A computer noted read or write errors on this card");
            sec_note(s, "Copy your files off, then test the card on a PC (H2testw or F3).");
        }
        if (st->clean && st->no_errors)
            sec_pass(s, "Marked as safely removed, no errors noted");
    }
    if (v->type == DM_FS_FAT32)
    {
        // the FAT specification calls what is in it "advisory only"
        if (!st->fsi_ok)
            sec_info(s, "No FSInfo sector (harmless)");
        else if (!st->fsi.sig_ok)
            sec_warn(s, "The FSInfo sector is damaged (it only holds the free space)");
        else if (st->usage_ok && st->fsi.free_count != 0xFFFFFFFFu && st->fsi.free_count != st->usage.free_clusters)
            sec_info(s, "The free space noted in FSInfo is out of date (harmless)");
        // fsck.fat: "This is mostly harmless."
        if (st->backup_ok == 0)
            sec_info(s, "The backup boot sector differs from the first one");
        else if (st->backup_ok == 1)
            sec_pass(s, "The backup boot sector matches");
    }
    if (st->fatdiff > 0)
        sec_warn(s, "The FAT copies differ in %ld {1?sector|sectors}", (long)st->fatdiff);
    else if (st->fatdiff == 0)
        sec_pass(s, "The FAT copies are identical");
}

void dm_storage_report(const dm_storage *st, dm_section *s, dm_target target)
{
    char a[24], b[24];
    if (st->rc == DM_FAT_E_IO)
    {
        sec_fail(s, "The card does not respond (read error at sector 0)");
        return;
    }
    if (st->gpt)
    {
        sec_fail(s, "GPT partition table: DS homebrew cannot read it");
        sec_note(s, "Copy your files off, then partition the card again with an MBR table.");
    }
    if (st->superfloppy)
        sec_info(s, "No partition table: the file system starts at sector 0");
    else if (st->mbr.nparts > 1)
        sec_info(s, "%d partitions; DS homebrew uses the first one with FAT", st->mbr.nparts);

    if (st->rc == DM_FAT_E_EXFAT || st->rc == DM_FAT_E_NTFS)
    {
        sec_fail(s, "The card is formatted as %s", dm_fs_name(st->v.type));
        sec_note(s, "DS homebrew needs FAT32. Copy your files off and format the card as FAT32 with 32 KB clusters.");
        return;
    }
    if (st->rc != DM_FAT_OK)
    {
        sec_fail(s, "No readable FAT file system found (error %d)", st->rc);
        return;
    }
    const dm_fat *v = &st->v;
    if (v->type_mismatch)
    {
        // The number of clusters decides between FAT16 and FAT32 (specification, 3.5).
        sec_warn(s, "FAT32 with only %lu clusters", (unsigned long)v->num_clusters);
        sec_note(s, "DS homebrew takes a card with so few clusters for FAT16 and cannot read it. Copy your files off and "
                    "format the card again.");
    }
    else
        sec_pass(s, "The file system is %s", dm_fs_name(v->type));

    uint64_t end = (uint64_t)v->part_lba + v->total_sectors;
    if (!st->superfloppy)
        end = DM_MAX(end, (uint64_t)st->mbr.p[st->part_index].lba + st->mbr.p[st->part_index].sectors);
    if (st->dev_sectors && end > st->dev_sectors)
    {
        sec_fail(s, "The file system goes past the end of the card");
        sec_note(s, "Nothing can be stored there. Copy your files off and format the card again.");
    }
    if (!st->superfloppy)
        partition_report(st, s);

    if (target == DM_TARGET_TWL)
    {
        dm_fmt_size(a, sizeof(a), v->cluster_bytes);
        if (v->cluster_bytes == 32768)
            sec_pass(s, "Cluster size 32 KB, as dsi.cfw.guide recommends");
        else
            sec_info(s, "Cluster size %s (dsi.cfw.guide recommends 32 KB)", a);
    }
    marks_report(st, s);
    if (v->io_errors)
        sec_fail(s, "%lu read {1?error|errors} while scanning", (unsigned long)v->io_errors);

    if (st->usage_ok)
    {
        uint64_t freeb = (uint64_t)st->usage.free_clusters * v->cluster_bytes;
        uint64_t total = (uint64_t)v->num_clusters * v->cluster_bytes;
        dm_fmt_size(a, sizeof(a), freeb);
        dm_fmt_size(b, sizeof(b), total);
        int pct = total ? (int)(freeb * 100 / total) : 0;
        if (freeb)
            sec_info(s, "%s free of %s (%d%%)", a, b, pct);
        else
            sec_warn(s, "The card is full (%s)", b);
        sec_bar(s, ST_NONE, 100 - pct, "Space used");
        if (st->usage.bad_clusters)
            sec_warn(s, "%lu {1?cluster|clusters} marked bad", (unsigned long)st->usage.bad_clusters);
    }
    if (st->chk_ran)
    {
        sec_head(s, "File system consistency");
        dm_chk_report(&st->chk, s);
    }
}
