// DS Medic - FAT repairs for the Repair Mode (see fatfix.h).
// SPDX-License-Identifier: MIT
#include "fatfix.h"
#include "dsinand.h"
#include "lang.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>

#define WHY(...)                                \
    do                                          \
    {                                           \
        if (why && wl)                          \
            phrase(why, wl, __VA_ARGS__);       \
    } while (0)

uint32_t dm_chk_errors(const dm_chk_result *r)
{
    return r->dir_errors + r->cross_links + r->loops + r->bad_chains + r->size_mismatch + r->bad_entries;
}

// Weighted score used to pick the better FAT copy (lower is better).
static uint64_t chk_weight(const dm_chk_result *r)
{
    return (uint64_t)r->dir_errors * 1000 + (uint64_t)(r->cross_links + r->loops) * 100 + (uint64_t)r->bad_chains * 50 +
           (uint64_t)r->size_mismatch * 20 + (uint64_t)r->bad_entries * 5 + r->lost_chains;
}

static bool is_alloc(uint32_t n)
{
    return n != 0 && n != 1 && n != DM_FAT_BAD && n != DM_FAT_ERR && !(n >= 0x0FFFFFF0u && n <= 0x0FFFFFF6u);
}

static bool copies_identical(dm_fat *v, char *why, size_t wl)
{
    for (int k = 1; k < v->num_fats; k++)
    {
        int32_t d = dm_fat_compare_copies(v, k, NULL, NULL);
        if (d < 0)
        {
            WHY("The FAT copies could not be read.");
            return false;
        }
        if (d > 0)
        {
            WHY("The FAT copies differ. Repair them first.");
            return false;
        }
    }
    return true;
}

static bool check_copy(dm_fat *v, int copy, dm_chk_result *r, uint8_t **refmap, dm_progress_fn cb, void *ctx)
{
    dm_chk_opts o;
    memset(&o, 0, sizeof(o));
    o.cb = cb;
    o.ctx = ctx;
    o.keep_refmap = refmap;
    v->active_copy = (uint8_t)copy;
    dm_fat_drop_cache(v);
    bool ok = dm_fat_check(v, &o, r);
    v->active_copy = 0;
    dm_fat_drop_cache(v);
    return ok && !r->cancelled;
}

// ---------------------------------------------------------------------------
// FAT copies

bool dm_fix_plan_fat_sync(dm_fat *v, dm_changeset *cs, int *src, uint32_t *nsec, uint32_t *src_errors,
                          dm_progress_fn cb, void *ctx, char *why, size_t wl)
{
    int src_l;
    uint32_t nsec_l, err_l;
    if (!src)
        src = &src_l;
    if (!nsec)
        nsec = &nsec_l;
    if (!src_errors)
        src_errors = &err_l;
    *src = 0;
    *nsec = 0;
    *src_errors = 0;
    if (v->num_fats < 2)
    {
        WHY("This volume has only one FAT.");
        return false;
    }
    if (v->num_fats > 4)
    {
        WHY("Unusual number of FAT copies (%u).", v->num_fats);
        return false;
    }
    // Check the file system as seen through each copy.
    uint64_t best = 0;
    for (int k = 0; k < v->num_fats; k++)
    {
        dm_chk_result r;
        if (!check_copy(v, k, &r, NULL, cb, ctx))
        {
            WHY("The check of FAT copy %d was cancelled or failed.", k + 1);
            return false;
        }
        if (r.truncated)
        {
            WHY("The volume is too large to check completely.");
            return false;
        }
        uint64_t w = chk_weight(&r);
        if (k == 0 || w < best)
        {
            best = w;
            *src = k;
            *src_errors = dm_chk_errors(&r);
        }
    }
    // Plan: every sector of the other copies that differs from the source.
    enum
    {
        CHUNK = 16
    };
    uint8_t *a = (uint8_t *)malloc(CHUNK * 512 * 2);
    if (!a)
    {
        WHY("Out of memory.");
        return false;
    }
    uint8_t *b = a + CHUNK * 512;
    for (int k = 0; k < v->num_fats; k++)
    {
        if (k == *src)
            continue;
        for (uint32_t s = 0; s < v->fat_size; s += CHUNK)
        {
            uint32_t n = DM_MIN((uint32_t)CHUNK, v->fat_size - s);
            uint32_t src_lba = v->fat_lba + (uint32_t)*src * v->fat_size + s;
            uint32_t dst_lba = v->fat_lba + (uint32_t)k * v->fat_size + s;
            if (!dm_bd_read(v->bd, src_lba, n, a) || !dm_bd_read(v->bd, dst_lba, n, b))
            {
                free(a);
                WHY("Read error in the FAT area.");
                return false;
            }
            for (uint32_t i = 0; i < n; i++)
                if (memcmp(a + i * 512, b + i * 512, 512) != 0)
                {
                    if (!dm_cs_put(cs, dst_lba + i, a + i * 512))
                    {
                        free(a);
                        WHY("Out of memory.");
                        return false;
                    }
                    (*nsec)++;
                }
            if (cb && (s % 1024) == 0)
                cb(ctx, (int)((uint64_t)s * 100 / v->fat_size), "Comparing FAT copies");
        }
    }
    free(a);
    if (*nsec == 0)
    {
        WHY("The FAT copies are already identical.");
        return false;
    }
    return true;
}

bool dm_fix_check_fat_sync(dm_fat *v, uint32_t errors_before, char *why, size_t wl)
{
    dm_fat_drop_cache(v);
    if (!copies_identical(v, why, wl))
        return false;
    dm_chk_result r;
    if (!check_copy(v, 0, &r, NULL, NULL, NULL))
    {
        WHY("The file system check after the repair failed.");
        return false;
    }
    if (dm_chk_errors(&r) > errors_before)
    {
        WHY("The file system has more errors than before.");
        return false;
    }
    return true;
}

// ---------------------------------------------------------------------------
// dirty flag

bool dm_fix_plan_dirty(dm_fat *v, dm_changeset *cs, dm_progress_fn cb, void *ctx, char *why, size_t wl)
{
    bool clean = true, noerr = true;
    if (v->type == DM_FS_FAT12 || !dm_fat_dirty_flags(v, &clean, &noerr))
    {
        WHY("This volume has no shutdown flag.");
        return false;
    }
    if (clean)
    {
        WHY("The volume is already marked as cleanly removed.");
        return false;
    }
    dm_chk_result r;
    if (!check_copy(v, 0, &r, NULL, cb, ctx))
    {
        WHY("The file system check was cancelled or failed.");
        return false;
    }
    if (dm_chk_errors(&r) || r.truncated)
    {
        WHY("The file system has errors, so the warning is kept. Check the card on a PC (chkdsk / fsck).");
        return false;
    }
    for (int k = 0; k < v->num_fats; k++)
    {
        uint8_t *p = dm_cs_sector(cs, v->fat_lba + (uint32_t)k * v->fat_size);
        if (!p)
        {
            WHY("Read error in the FAT area.");
            return false;
        }
        if (v->type == DM_FS_FAT32)
            dm_wr32le(p + 4, dm_rd32le(p + 4) | 0x08000000u);
        else
            dm_wr16le(p + 2, (uint16_t)(dm_rd16le(p + 2) | 0x8000u));
    }
    return true;
}

bool dm_fix_check_dirty(dm_fat *v, char *why, size_t wl)
{
    bool clean = false, noerr = false;
    dm_fat_drop_cache(v);
    if (!dm_fat_dirty_flags(v, &clean, &noerr) || !clean)
    {
        WHY("The volume is still marked as not safely removed.");
        return false;
    }
    return true;
}

// ---------------------------------------------------------------------------
// FSInfo

static bool fsinfo_sector_ok(const dm_fat *v)
{
    return v->type == DM_FS_FAT32 && v->fsinfo_sector != 0 && v->fsinfo_sector != 0xFFFF &&
           v->fsinfo_sector < v->reserved && v->fsinfo_sector != v->backup_boot;
}

bool dm_fix_plan_fsinfo(dm_fat *v, dm_changeset *cs, char *why, size_t wl)
{
    if (!fsinfo_sector_ok(v))
    {
        WHY("The boot sector does not point to a usable FSInfo sector, and DS Medic does not change boot "
            "sectors.");
        return false;
    }
    dm_fsinfo fi;
    if (dm_fat_fsinfo(v, &fi) && fi.sig_ok)
    {
        WHY("The FSInfo sector is fine.");
        return false;
    }
    dm_fat_usage u;
    v->active_copy = 0;
    if (!dm_fat_count(v, &u, NULL, NULL))
    {
        WHY("The FAT could not be read.");
        return false;
    }
    uint8_t s[512];
    memset(s, 0, sizeof(s));
    dm_wr32le(s, 0x41615252u);
    dm_wr32le(s + 484, 0x61417272u);
    dm_wr32le(s + 488, u.free_clusters);
    dm_wr32le(s + 492, 0xFFFFFFFFu); // no hint: drivers start searching at cluster 2
    dm_wr32le(s + 508, 0xAA550000u);
    if (!dm_cs_put(cs, v->part_lba + v->fsinfo_sector, s))
    {
        WHY("Out of memory.");
        return false;
    }
    return true;
}

bool dm_fix_check_fsinfo(dm_fat *v, char *why, size_t wl)
{
    dm_fsinfo fi;
    if (!dm_fat_fsinfo(v, &fi) || !fi.sig_ok)
    {
        WHY("The FSInfo sector is still damaged.");
        return false;
    }
    return true;
}

// ---------------------------------------------------------------------------
// backup boot sector

bool dm_fix_plan_backup_boot(dm_fat *v, dm_changeset *cs, char *why, size_t wl)
{
    int st = dm_fat_backup_boot_ok(v);
    if (st < 0)
    {
        WHY("This volume has no usable backup boot sector.");
        return false;
    }
    if (st == 1)
    {
        WHY("The backup boot sector already matches.");
        return false;
    }
    if (v->backup_boot == v->fsinfo_sector || v->backup_boot < 2)
    {
        WHY("The backup boot sector position is unusual.");
        return false;
    }
    uint8_t s[512];
    if (!dm_bd_read(v->bd, v->part_lba, 1, s) || s[510] != 0x55 || s[511] != 0xAA)
    {
        WHY("The primary boot sector could not be read or is not valid.");
        return false;
    }
    if (!dm_cs_put(cs, v->part_lba + v->backup_boot, s))
    {
        WHY("Out of memory.");
        return false;
    }
    return true;
}

bool dm_fix_check_backup_boot(dm_fat *v, char *why, size_t wl)
{
    if (dm_fat_backup_boot_ok(v) != 1)
    {
        WHY("The backup boot sector still differs.");
        return false;
    }
    return true;
}

// ---------------------------------------------------------------------------
// lost clusters

bool dm_fix_plan_lost(dm_fat *v, dm_changeset *cs, uint32_t *freed, dm_progress_fn cb, void *ctx, char *why,
                      size_t wl)
{
    uint32_t freed_l;
    if (!freed)
        freed = &freed_l;
    *freed = 0;
    if (!copies_identical(v, why, wl))
        return false;
    dm_chk_result r;
    uint8_t *ref = NULL;
    if (!check_copy(v, 0, &r, &ref, cb, ctx) || !ref)
    {
        free(ref);
        WHY("The whole volume could not be checked, so lost clusters cannot be told apart safely.");
        return false;
    }
    if (dm_chk_errors(&r) || r.truncated)
    {
        free(ref);
        WHY("The file system has other errors. Fix those on a PC first (chkdsk / fsck).");
        return false;
    }
    if (r.lost_clusters == 0)
    {
        free(ref);
        WHY("No lost clusters were found.");
        return false;
    }
    uint32_t last = v->num_clusters + 2;
    for (uint32_t c = 2; c < last; c++)
    {
        if (ref[c >> 3] & (1u << (c & 7)))
            continue;
        uint32_t n = dm_fat_next(v, c, 0);
        if (n == DM_FAT_ERR)
        {
            free(ref);
            WHY("Read error in the FAT area.");
            return false;
        }
        if (!is_alloc(n))
            continue;
        if (!dm_cs_fat_set(cs, v, -1, c, 0))
        {
            free(ref);
            WHY("Out of memory.");
            return false;
        }
        (*freed)++;
        if (cb && (c & 0x3FFF) == 0)
            cb(ctx, (int)((uint64_t)c * 100 / last), "Planning");
    }
    free(ref);
    if (*freed != r.lost_clusters)
    {
        WHY("The lost cluster count changed while planning.");
        return false;
    }
    // Keep a valid FSInfo free count in step.
    dm_fsinfo fi;
    if (v->type == DM_FS_FAT32 && fsinfo_sector_ok(v) && dm_fat_fsinfo(v, &fi) && fi.sig_ok)
    {
        dm_fat_usage u;
        if (!dm_fat_count(v, &u, NULL, NULL))
        {
            WHY("The FAT could not be read.");
            return false;
        }
        uint8_t *p = dm_cs_sector(cs, v->part_lba + v->fsinfo_sector);
        if (!p)
        {
            WHY("The FSInfo sector could not be read.");
            return false;
        }
        dm_wr32le(p + 488, u.free_clusters + *freed);
    }
    return true;
}

bool dm_fix_check_lost(dm_fat *v, char *why, size_t wl)
{
    dm_chk_result r;
    dm_fat_drop_cache(v);
    if (!check_copy(v, 0, &r, NULL, NULL, NULL))
    {
        WHY("The file system check after the repair failed.");
        return false;
    }
    if (r.lost_clusters || dm_chk_errors(&r))
    {
        WHY("The file system still reports problems.");
        return false;
    }
    return copies_identical(v, why, wl);
}

// ---------------------------------------------------------------------------
// twin files (TWLCFG0.dat / TWLCFG1.dat)

static bool chain_len(dm_fat *v, uint32_t c, uint32_t want, uint32_t *list)
{
    for (uint32_t i = 0; i < want; i++)
    {
        if (!dm_fat_clus_ok(v, c))
            return false;
        if (list)
            list[i] = c;
        uint32_t n = dm_fat_next(v, c, 0);
        if (i + 1 == want)
            return dm_fat_is_eoc(n);
        c = n;
    }
    return false;
}

// "TWLCFG1.dat" -> "TWLCFG1 DAT"
static bool make_83(const char *name, char out[11])
{
    memset(out, ' ', 11);
    const char *dot = strrchr(name, '.');
    size_t base = dot ? (size_t)(dot - name) : strlen(name);
    size_t ext = dot ? strlen(dot + 1) : 0;
    if (base == 0 || base > 8 || ext > 3)
        return false;
    for (size_t i = 0; i < base + (dot ? 1 + ext : 0); i++)
    {
        if (dot && name + i == dot)
            continue;
        unsigned char ch = (unsigned char)name[i];
        if (ch <= 0x20 || ch >= 0x7F || strchr("\"*+,/:;<=>?[\\]|.", ch))
            return false;
        ch = (unsigned char)toupper(ch);
        if (name + i < (dot ? dot : name + base))
            out[i] = (char)ch;
        else
            out[8 + (name + i - dot - 1)] = (char)ch;
    }
    return true;
}

static bool data_blank(const uint8_t *d, uint32_t n)
{
    bool z = true, ff = true;
    for (uint32_t i = 0; i < n; i++)
    {
        z &= d[i] == 0;
        ff &= d[i] == 0xFF;
    }
    return z || ff;
}

// Loads the twin; returns its data padded to whole clusters (caller frees).
static uint8_t *load_twin(dm_fat *v, const char *twin, dm_fat_dirent *te, uint32_t *ncl, char *why, size_t wl)
{
    if (!dm_fat_lookup(v, twin, te) || (te->attr & DM_ATTR_DIR) || te->size == 0 || te->cluster == 0)
    {
        WHY("The twin file %s is missing or empty too.", twin);
        return NULL;
    }
    *ncl = (te->size + v->cluster_bytes - 1) / v->cluster_bytes;
    if (*ncl > 64)
    {
        WHY("The file is larger than expected.");
        return NULL;
    }
    if (!chain_len(v, te->cluster, *ncl, NULL))
    {
        WHY("The twin file %s is damaged too.", twin);
        return NULL;
    }
    uint8_t *buf = (uint8_t *)calloc(*ncl, v->cluster_bytes);
    if (!buf)
    {
        WHY("Out of memory.");
        return NULL;
    }
    if (dm_fat_read(v, te, 0, buf, te->size) != (int32_t)te->size)
    {
        free(buf);
        WHY("The twin file %s could not be read.", twin);
        return NULL;
    }
    if (data_blank(buf, te->size))
    {
        free(buf);
        WHY("The twin file %s is blank too.", twin);
        return NULL;
    }
    if (!dm_dsi_settings_ok(buf, te->size))
    {
        free(buf);
        WHY("The checksum of the twin file %s is wrong.", twin);
        return NULL;
    }
    return buf;
}

bool dm_fix_plan_twin(dm_fat *v, dm_changeset *cs, const char *path, const char *twin, bool *creates, char *why,
                      size_t wl)
{
    bool creates_l;
    if (!creates)
        creates = &creates_l;
    *creates = false;
    v->active_copy = 0;
    dm_fat_drop_cache(v);
    dm_fat_dirent te, fe;
    uint32_t ncl = 0;
    uint8_t *buf = load_twin(v, twin, &te, &ncl, why, wl);
    if (!buf)
        return false;
    bool ok = false;
    uint32_t *list = (uint32_t *)calloc(ncl, sizeof(uint32_t));
    if (!list)
    {
        WHY("Out of memory.");
        goto out;
    }
    if (!copies_identical(v, why, wl))
        goto out;

    bool exists = dm_fat_lookup(v, path, &fe);
    bool empty_entry = exists && !(fe.attr & DM_ATTR_DIR) && fe.size == 0 && fe.cluster == 0;
    if (exists && !empty_entry)
    {
        if (fe.attr & DM_ATTR_DIR)
        {
            WHY("%s is a folder.", path);
            goto out;
        }
        // Damaged contents, same size: overwrite the data in place.
        if (fe.size != te.size || fe.cluster == 0 || !chain_len(v, fe.cluster, ncl, list))
        {
            WHY("The damaged file has a different size or layout, so DS Medic leaves it alone.");
            goto out;
        }
        // Only a blank (erased) file is rebuilt: a file with contents of its
        // own is never overwritten, even when it differs from its twin.
        {
            uint8_t *cur = (uint8_t *)malloc((size_t)ncl * v->cluster_bytes);
            bool blank = cur && dm_fat_read(v, &fe, 0, cur, fe.size) == (int32_t)fe.size && data_blank(cur, fe.size);
            if (!cur)
                WHY("Out of memory.");
            else if (!blank)
                WHY("%s is not blank, so DS Medic leaves it alone.", path);
            free(cur);
            if (!blank)
                goto out;
        }
        for (uint32_t j = 0; j < ncl; j++)
            for (uint32_t s = 0; s < v->sec_per_clus; s++)
                if (!dm_cs_put(cs, dm_fat_clus_lba(v, list[j]) + s, buf + (size_t)j * v->cluster_bytes + s * 512))
                {
                    WHY("Out of memory.");
                    goto out;
                }
        ok = true;
        goto out;
    }

    // Missing (or an empty entry): create the file next to its twin.
    {
        const char *slash = strrchr(path, '/');
        const char *tslash = strrchr(twin, '/');
        if (!slash || !tslash || (slash - path) != (tslash - twin) || strncmp(path, twin, (size_t)(slash - path)) != 0)
        {
            WHY("The file and its twin are not in the same folder.");
            goto out;
        }
        char name83[11];
        if (!make_83(slash + 1, name83))
        {
            WHY("Unsupported file name.");
            goto out;
        }
        // Parent folder
        char dir[128];
        size_t dl = (size_t)(slash - path);
        if (dl >= sizeof(dir))
            goto out;
        memcpy(dir, path, dl);
        dir[dl] = '\0';
        uint32_t dcl = 0;
        if (dl > 0)
        {
            dm_fat_dirent de;
            if (!dm_fat_lookup(v, dir, &de) || !(de.attr & DM_ATTR_DIR) || de.cluster == 0)
            {
                WHY("The folder %s cannot be found.", dir);
                goto out;
            }
            dcl = de.cluster;
        }
        // Directory slot: the empty entry, or a free one (scan the raw entries)
        uint32_t slot_lba = 0, slot_off = 0;
        bool found = false;
        uint8_t sec[512];
        if (empty_entry)
        {
            found = true;
            slot_lba = fe.ent_lba;
            slot_off = fe.ent_off;
            const uint8_t *ep = dm_cs_sector(cs, slot_lba);
            if (!ep)
                goto rd_err;
            memcpy(name83, ep + slot_off, 11); // keep the existing name
        }
        else if (dcl == 0 && v->type != DM_FS_FAT32)
        {
            for (uint32_t s = 0; s < v->root_sectors && !found; s++)
            {
                if (!dm_bd_read(v->bd, v->root_lba + s, 1, sec))
                    goto rd_err;
                for (uint32_t o = 0; o < 512 && !found; o += 32)
                    if (sec[o] == 0x00 || sec[o] == 0xE5)
                    {
                        found = true;
                        slot_lba = v->root_lba + s;
                        slot_off = o;
                    }
            }
        }
        else
        {
            uint32_t c = dcl ? dcl : v->root_cluster;
            for (uint32_t hops = 0; !found && dm_fat_clus_ok(v, c) && hops < 4096; hops++)
            {
                for (uint32_t s = 0; s < v->sec_per_clus && !found; s++)
                {
                    uint32_t lba = dm_fat_clus_lba(v, c) + s;
                    if (!dm_bd_read(v->bd, lba, 1, sec))
                        goto rd_err;
                    for (uint32_t o = 0; o < 512 && !found; o += 32)
                        if (sec[o] == 0x00 || sec[o] == 0xE5)
                        {
                            found = true;
                            slot_lba = lba;
                            slot_off = o;
                        }
                }
                uint32_t n = dm_fat_next(v, c, 0);
                if (dm_fat_is_eoc(n))
                    break;
                c = n;
            }
        }
        if (!found)
        {
            WHY("The folder %s has no free entry.", dir[0] ? dir : "/");
            goto out;
        }
        // Allocate free clusters (free in every copy).
        uint32_t got = 0;
        for (uint32_t c = 2; c < v->num_clusters + 2 && got < ncl; c++)
        {
            bool fr = true;
            for (int k = 0; k < v->num_fats && fr; k++)
                fr = dm_fat_next(v, c, k) == 0;
            if (fr)
                list[got++] = c;
        }
        if (got < ncl)
        {
            WHY("Not enough free space on the volume.");
            goto out;
        }
        for (uint32_t j = 0; j < ncl; j++)
        {
            if (!dm_cs_fat_set(cs, v, -1, list[j], j + 1 < ncl ? list[j + 1] : DM_FAT_EOC))
            {
                WHY("Out of memory.");
                goto out;
            }
            for (uint32_t s = 0; s < v->sec_per_clus; s++)
                if (!dm_cs_put(cs, dm_fat_clus_lba(v, list[j]) + s, buf + (size_t)j * v->cluster_bytes + s * 512))
                {
                    WHY("Out of memory.");
                    goto out;
                }
        }
        // Directory entry: the twin's entry with the new name and clusters.
        uint8_t ent[32];
        const uint8_t *tp = dm_cs_sector(cs, te.ent_lba);
        if (!tp)
            goto rd_err;
        memcpy(ent, tp + te.ent_off, 32);
        memcpy(ent, name83, 11);
        dm_wr16le(ent + 26, (uint16_t)list[0]);
        dm_wr16le(ent + 20, v->type == DM_FS_FAT32 ? (uint16_t)(list[0] >> 16) : 0);
        dm_wr32le(ent + 28, te.size);
        uint8_t *sp = dm_cs_sector(cs, slot_lba);
        if (!sp)
            goto rd_err;
        memcpy(sp + slot_off, ent, 32);
        // FAT32: keep a known FSInfo free count in step.
        dm_fsinfo fi;
        if (v->type == DM_FS_FAT32 && fsinfo_sector_ok(v) && dm_fat_fsinfo(v, &fi) && fi.sig_ok &&
            fi.free_count != 0xFFFFFFFFu && fi.free_count >= ncl)
        {
            uint8_t *p = dm_cs_sector(cs, v->part_lba + v->fsinfo_sector);
            if (!p)
                goto rd_err;
            dm_wr32le(p + 488, fi.free_count - ncl);
        }
        *creates = true;
        ok = true;
        goto out;
    }
rd_err:
    WHY("Read error while planning.");
out:
    free(list);
    free(buf);
    return ok && !cs->failed;
}

bool dm_fix_check_twin(dm_fat *v, const char *path, const char *twin, char *why, size_t wl)
{
    dm_fat_drop_cache(v);
    dm_fat_dirent te, fe;
    if (!dm_fat_lookup(v, twin, &te) || !dm_fat_lookup(v, path, &fe) || fe.size != te.size)
    {
        WHY("%s is still missing.", path);
        return false;
    }
    uint32_t n = te.size;
    uint8_t *a = (uint8_t *)malloc(n), *b = (uint8_t *)malloc(n);
    bool ok = a && b && dm_fat_read(v, &te, 0, a, n) == (int32_t)n && dm_fat_read(v, &fe, 0, b, n) == (int32_t)n &&
              memcmp(a, b, n) == 0;
    free(a);
    free(b);
    if (!ok)
    {
        WHY("%s does not read back the same as its twin.", path);
        return false;
    }
    return copies_identical(v, why, wl);
}
