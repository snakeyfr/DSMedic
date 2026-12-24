// DS Medic - the DSi's NAND: the check.
//
// Partition table, the system partition (twln) with its files and titles, and
// the photo partition (twlp). Overview of all parts: dsinand.h.
// SPDX-License-Identifier: MIT
#include "dsinand_parts.h"

#include <string.h>

#include "photos.h"

bool nand_progress(const dm_nand_opts *o, int pct, const char *what)
{
    return !(o && o->cb) || o->cb(o->ctx, pct, what);
}

bool nand_read_start(dm_fat *v, const char *path, uint8_t *buf, uint32_t cap, uint32_t *size)
{
    dm_fat_dirent e;
    *size = 0;
    if (!dm_fat_lookup(v, path, &e) || (e.attr & DM_ATTR_DIR))
        return false;
    *size = e.size;
    uint32_t n = DM_MIN(e.size, cap);
    return dm_fat_read(v, &e, 0, buf, n) == (int32_t)n;
}

// The folder check of a partition, as the part lo..hi of the whole progress. false = stopped by the user.
typedef struct
{
    const dm_nand_opts *o;
    int lo, hi;
} part_progress;

static bool part_cb(void *ctx, int pct, const char *what)
{
    const part_progress *p = ctx;
    return pct >= 100 || nand_progress(p->o, p->lo + pct * (p->hi - p->lo) / 100, what);
}

static bool check_folders(dm_fat *v, const dm_nand_opts *o, int lo, int hi, dm_chk_result *r, bool *ran)
{
    part_progress p = { o, lo, hi };
    dm_chk_opts co = { 0 };
    co.cb = part_cb;
    co.ctx = &p;
    *ran = dm_fat_check(v, &co, r);
    return *ran;
}

bool dm_nand_analyze(dm_nand *n, const dm_blockdev *bd, const uint8_t *raw0, const dm_nand_opts *o)
{
    memset(n, 0, sizeof(*n));
    n->bd = bd;
    n->total_sectors = bd->num_sectors;
    n->main_rc = n->photo_rc = DM_FAT_E_NOFS;
    if (raw0 && memcmp(raw0 + 0x100, "NCSD", 4) == 0)
    {
        n->is_3ds = true;
        return true;
    }
    if (!nand_progress(o, 0, "Reading partition table"))
        return false;
    uint8_t s[512];
    if (!dm_bd_read(bd, 0, 1, s))
        return true;
    n->mbr_ok = dm_mbr_parse(s, &n->mbr);
    n->boot_code_zero = true;
    for (int i = 0; i < 0x1BE; i++)
        if (s[i])
            n->boot_code_zero = false;
    n->mbr_layout_ok = n->mbr_ok && n->mbr.p[0].lba == DM_DSI_P0_LBA && n->mbr.p[0].sectors == DM_DSI_P0_SIZE &&
                       n->mbr.p[0].type == 0x06 && n->mbr.p[1].lba == DM_DSI_P1_LBA &&
                       n->mbr.p[1].sectors == DM_DSI_P1_SIZE && n->mbr.p[1].type == 0x06;

    // Mount by the real table when present, else fall back to the known layout.
    uint32_t p0 = DM_DSI_P0_LBA, p0n = DM_DSI_P0_SIZE, p1 = DM_DSI_P1_LBA, p1n = DM_DSI_P1_SIZE;
    if (n->mbr_ok && n->mbr.p[0].type && n->mbr.p[0].sectors)
    {
        p0 = n->mbr.p[0].lba;
        p0n = n->mbr.p[0].sectors;
    }
    if (n->mbr_ok && n->mbr.p[1].type && n->mbr.p[1].sectors)
    {
        p1 = n->mbr.p[1].lba;
        p1n = n->mbr.p[1].sectors;
    }
    n->main_rc = dm_fat_mount(&n->main, bd, p0, p0n);
    n->photo_rc = dm_fat_mount(&n->photo, bd, p1, p1n);

    if (n->main_rc == DM_FAT_OK)
    {
        if (!nand_progress(o, 5, "Counting free space"))
            return false;
        n->main_usage_ok = dm_fat_count(&n->main, &n->main_usage, NULL, NULL);
        n->main_fatdiff = (o && o->compare_fats) ? dm_fat_compare_copies(&n->main, 1, NULL, NULL) : -2;

        if (!nand_progress(o, 10, "Checking system files") || !nand_check_files(n, o))
            return false;
        if (!nand_progress(o, 30, "Scanning titles") || !nand_check_titles(n, o))
            return false;

        if (o && o->run_chkdsk)
        {
            if (!nand_progress(o, 90, "Checking system partition"))
                return false;
            if (!check_folders(&n->main, o, 90, 96, &n->main_chk, &n->main_chk_ran))
            {
                n->no_memory = n->main_chk.no_memory;
                return false;
            }
        }
    }
    if (n->photo_rc == DM_FAT_OK)
    {
        n->photo_usage_ok = dm_fat_count(&n->photo, &n->photo_usage, NULL, NULL);
        n->photo_fatdiff = (o && o->compare_fats) ? dm_fat_compare_copies(&n->photo, 1, NULL, NULL) : -2;
        n->photo_count = (uint32_t)DM_MAX(dm_photos_each(&n->photo, NULL, NULL), 0);
        if (o && o->run_chkdsk)
        {
            if (!nand_progress(o, 96, "Checking photo partition"))
                return false;
            if (!check_folders(&n->photo, o, 96, 100, &n->photo_chk, &n->photo_chk_ran))
            {
                n->no_memory = n->photo_chk.no_memory;
                return false;
            }
        }
    }
    nand_progress(o, 100, "Done");
    return true;
}

uint32_t dm_nand_used(const dm_blockdev *bd)
{
    if (bd->num_sectors == DM_DSI_NAND_240 || bd->num_sectors == DM_DSI_NAND_245)
        return bd->num_sectors;
    uint32_t end = 0;
    uint8_t s[512];
    dm_mbr m;
    if (dm_bd_read(bd, 0, 1, s) && dm_mbr_parse(s, &m))
        for (int i = 0; i < 4; i++)
            if (m.p[i].type && m.p[i].sectors && m.p[i].lba + m.p[i].sectors > end)
                end = m.p[i].lba + m.p[i].sectors;
    // no partition table, or nonsense in it
    if (end < DM_DSI_P1_LBA + DM_DSI_P1_SIZE || end > DM_DSI_NAND_245)
        end = DM_DSI_NAND_240;
    return bd->num_sectors && bd->num_sectors < end ? bd->num_sectors : end;
}
