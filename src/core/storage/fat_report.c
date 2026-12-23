// DS Medic - what the FAT checks found, as lines of a result.
// SPDX-License-Identifier: MIT
#include "dm_fat.h"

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
