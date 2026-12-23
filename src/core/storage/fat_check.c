// DS Medic - checks a whole FAT file system, as chkdsk or fsck do: every
// folder, and every chain of clusters. It only reads.
// SPDX-License-Identifier: MIT
#include "dm_fat.h"
#include "fat_parts.h"
#include "lang.h"

#include <stdlib.h>
#include <string.h>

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
        if (!dm_fat_clus_ok(v, c))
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
            if (e.cluster != 0 && !dm_fat_clus_ok(v, e.cluster))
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
                if (tgt && dm_fat_clus_ok(v, n))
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
