// DS Medic - repairs a file that exists twice, like the DSi's settings: the
// good one is copied over the bad or missing one.
// SPDX-License-Identifier: MIT
#include "fatfix_parts.h"

#include <ctype.h>
#include <stdlib.h>
#include <string.h>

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

// Looks for a free entry in one sector of a folder: 1 = found, 0 = go on, -1 = there is none. Behind the end of a
// folder all has to be empty: when an entry takes the place of the end mark, what comes after it is in the folder too.
static int free_entry(const uint8_t sec[512], uint32_t *off)
{
    for (uint32_t o = 0; o < 512; o += 32)
        if (sec[o] == 0x00 || sec[o] == 0xE5)
        {
            *off = o;
            return sec[o] == 0x00 && o + 32 < 512 && sec[o + 32] ? -1 : 1;
        }
    return 0;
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
    if (!fix_copies_identical(v, why, wl))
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
        int found = 0;
        uint8_t sec[512];
        if (empty_entry)
        {
            found = 1;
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
                slot_lba = v->root_lba + s;
                if (!dm_bd_read(v->bd, slot_lba, 1, sec))
                    goto rd_err;
                found = free_entry(sec, &slot_off);
            }
        }
        else
        {
            uint32_t c = dcl ? dcl : v->root_cluster;
            for (uint32_t hops = 0; !found && dm_fat_clus_ok(v, c) && hops < 4096; hops++)
            {
                for (uint32_t s = 0; s < v->sec_per_clus && !found; s++)
                {
                    slot_lba = dm_fat_clus_lba(v, c) + s;
                    if (!dm_bd_read(v->bd, slot_lba, 1, sec))
                        goto rd_err;
                    found = free_entry(sec, &slot_off);
                }
                uint32_t n = dm_fat_next(v, c, 0);
                if (dm_fat_is_eoc(n))
                    break;
                c = n;
            }
        }
        if (found <= 0)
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
        if (v->type == DM_FS_FAT32 && fix_fsinfo_ok(v) && dm_fat_fsinfo(v, &fi) && fi.sig_ok &&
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
    return fix_copies_identical(v, why, wl);
}
