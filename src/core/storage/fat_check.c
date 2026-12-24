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

typedef struct
{
    dm_fat *v;
    dm_chk_result *r;
    dm_progress_fn cb;
    void *ctx;
    uint8_t *used;   // one bit per cluster: a file or folder has it. NULL: too little memory for that
    chk_dir *dirs;   // the folders found so far. They are read in this order
    uint32_t ndirs, dirs_room, max_dirs;
    uint32_t entries, max_entries;
} checker;

static bool bit(const uint8_t *map, uint32_t c)
{
    return map[c >> 3] >> (c & 7) & 1;
}

static void set_bit(uint8_t *map, uint32_t c)
{
    map[c >> 3] |= (uint8_t)(1u << (c & 7));
}

// Values that never stand for the next cluster of a chain
static bool reserved(uint32_t n)
{
    return n == 1 || (n >= 0x0FFFFFF0u && n <= 0x0FFFFFF6u);
}

// The first problem is named in the result; the others are only counted.
static void problem(checker *k, uint32_t *count, const char *dir, const char *name, const char *what)
{
    (*count)++;
    if (k->r->first_problem[0] == '\0')
        phrase(k->r->first_problem, sizeof(k->r->first_problem), "%s/%s: %s", dir, name, what);
}

static bool go_on(checker *k, int percent, const char *what)
{
    if (k->cb && !k->cb(k->ctx, percent, what))
        k->r->cancelled = true;
    return !k->r->cancelled;
}

// ---- chains ------------------------------------------------------------------

// Follows a chain and marks its clusters as used. Returns its length.
static uint32_t walk_chain(checker *k, uint32_t start, const char *dir, const char *name, bool *broken)
{
    dm_fat *v = k->v;
    dm_chk_result *r = k->r;
    uint32_t c = start, len = 0;
    *broken = true; // until its end is found
    while (true)
    {
        if (!dm_fat_clus_ok(v, c))
        {
            problem(k, &r->bad_chains, dir, name, "chain leaves the volume");
            return len;
        }
        if (k->used && bit(k->used, c))
        {
            problem(k, &r->cross_links, dir, name, "cross-linked cluster");
            return len;
        }
        if (k->used)
            set_bit(k->used, c);
        if (++len > v->num_clusters)
        {
            problem(k, &r->loops, dir, name, "cluster chain loops");
            return len;
        }
        uint32_t n = dm_fat_next(v, c, v->active_copy);
        if (n == DM_FAT_ERR)
        {
            r->dir_errors++;
            return len;
        }
        if (dm_fat_is_eoc(n))
        {
            *broken = false;
            return len;
        }
        if (n == 0)
        {
            problem(k, &r->bad_chains, dir, name, "chain runs into a free cluster");
            return len;
        }
        if (n == DM_FAT_BAD || reserved(n))
        {
            problem(k, &r->bad_chains, dir, name, "chain hits a bad/reserved cluster");
            return len;
        }
        c = n;
    }
}

// ---- folders and files ----------------------------------------------------------

// Folders are read later: they go to the end of the list.
static void add_folder(checker *k, uint32_t cluster, int depth, const char *name)
{
    if (k->ndirs >= k->max_dirs)
    {
        k->r->truncated = true;
        return;
    }
    if (k->ndirs == k->dirs_room)
    {
        uint32_t room = k->dirs_room ? k->dirs_room * 2 : 64;
        chk_dir *more = realloc(k->dirs, room * sizeof(chk_dir));
        if (!more)
        {
            k->r->truncated = true;
            return;
        }
        k->dirs = more;
        k->dirs_room = room;
    }
    chk_dir *d = &k->dirs[k->ndirs++];
    d->cluster = cluster;
    d->depth = (uint16_t)depth;
    dm_strlcpy(d->name, name, sizeof(d->name));
}

// "." and ".." must be the first two entries of a folder, but not of the top one.
static void check_dots(checker *k, const chk_dir *dir, const dm_fat_dirent *e, int pos)
{
    bool one_dot = e->short_name[1] == '\0';
    if (dir->cluster == 0 || pos != (one_dot ? 1 : 2))
        problem(k, &k->r->bad_entries, dir->name, e->short_name, "misplaced dot entry");
    else if (one_dot && e->cluster != dir->cluster)
        problem(k, &k->r->bad_entries, dir->name, ".", "'.' points elsewhere");
}

static bool name_ok(const char *name)
{
    if (!name[0])
        return false;
    for (const char *c = name; *c; c++)
        if ((uint8_t)*c < 0x20 || strchr("\"*+,/:;<=>?[\\]|", *c))
            return false;
    return true;
}

static void check_folder_entry(checker *k, const chk_dir *dir, const dm_fat_dirent *e)
{
    k->r->dirs++;
    if (e->cluster == 0)
    {
        problem(k, &k->r->bad_entries, dir->name, e->name, "folder without clusters");
        return;
    }
    bool broken;
    walk_chain(k, e->cluster, dir->name, e->name, &broken);
    if (!broken)
        add_folder(k, e->cluster, dir->depth + 1, e->name);
}

static void check_file_entry(checker *k, const chk_dir *dir, const dm_fat_dirent *e)
{
    dm_chk_result *r = k->r;
    r->files++;
    if (e->cluster == 0)
    {
        if (e->size != 0)
            problem(k, &r->bad_entries, dir->name, e->name, "has a size but no data");
        return;
    }
    bool broken;
    uint32_t need = (uint32_t)(((uint64_t)e->size + k->v->cluster_bytes - 1) / k->v->cluster_bytes);
    uint32_t len = walk_chain(k, e->cluster, dir->name, e->name, &broken);
    if (len < need)
        problem(k, &r->size_mismatch, dir->name, e->name, "file is shorter than its size");
    else if (len > need && !broken)
        r->size_overalloc++;
}

static void check_folder(checker *k, const chk_dir *dir, dm_fat_dir *d)
{
    dm_chk_result *r = k->r;
    r->max_depth = DM_MAX(r->max_depth, dir->depth);
    if (!dm_fat_opendir(k->v, dir->cluster, d))
    {
        r->dir_errors++;
        return;
    }
    dm_fat_dirent e;
    int got;
    for (int pos = 1; (got = dm_fat_readdir(d, &e)) == 1; pos++)
    {
        if (++k->entries > k->max_entries)
        {
            r->truncated = true;
            return;
        }
        if (strcmp(e.short_name, ".") == 0 || strcmp(e.short_name, "..") == 0)
        {
            check_dots(k, dir, &e, pos);
            continue;
        }
        if (!name_ok(e.short_name))
            problem(k, &r->bad_entries, dir->name, e.short_name, "invalid file name");
        if (e.cluster != 0 && !dm_fat_clus_ok(k->v, e.cluster))
            problem(k, &r->bad_entries, dir->name, e.name, "start cluster out of range");
        else if (e.attr & DM_ATTR_DIR)
            check_folder_entry(k, dir, &e);
        else
            check_file_entry(k, dir, &e);
    }
    if (got < 0)
        problem(k, &r->dir_errors, dir->name, "", "folder unreadable or chain broken");
}

// Reads every folder, beginning with the top one. False: too little memory.
static bool check_folders(checker *k)
{
    dm_fat_dir *d = malloc(sizeof(*d)); // too big for the stack
    add_folder(k, 0, 0, "");
    if (!d || !k->ndirs)
    {
        free(d);
        return false;
    }
    if (k->v->type == DM_FS_FAT32) // its top folder is a chain, too
    {
        bool broken;
        walk_chain(k, k->v->root_cluster, "", "(root)", &broken);
    }
    for (uint32_t i = 0; i < k->ndirs && k->entries <= k->max_entries; i++)
    {
        if (!go_on(k, (int)((i + 1) * 90 / (k->ndirs + 1)), "Checking folders"))
            break;
        chk_dir dir = k->dirs[i]; // a copy: the list moves when it grows
        check_folder(k, &dir, d);
    }
    free(d);
    return true;
}

// ---- lost clusters: in use, says the FAT, but by no file or folder ----------------

// A lost chain begins at a lost cluster that no other lost one points to.
static void count_lost_chains(checker *k, const uint8_t *pointed_to)
{
    uint32_t end = k->v->num_clusters + 2;
    for (uint32_t c = 2; c < end; c++)
    {
        if (bit(k->used, c) || bit(pointed_to, c))
            continue;
        uint32_t n = dm_fat_next(k->v, c, k->v->active_copy);
        if (n != 0 && n != DM_FAT_BAD && n != DM_FAT_ERR && !reserved(n))
            k->r->lost_chains++;
    }
}

static void find_lost(checker *k)
{
    dm_fat *v = k->v;
    dm_chk_result *r = k->r;
    uint32_t end = v->num_clusters + 2;
    uint8_t *pointed_to = calloc(1, (end + 7) / 8);
    for (uint32_t c = 2; c < end; c++)
    {
        uint32_t n = dm_fat_next(v, c, v->active_copy);
        if (n == DM_FAT_ERR)
            break;
        if (n == DM_FAT_BAD)
        {
            r->bad_clusters++;
            continue;
        }
        if (n == 0 || reserved(n))
            continue;
        if (!bit(k->used, c))
        {
            r->lost_clusters++;
            if (pointed_to && dm_fat_clus_ok(v, n))
                set_bit(pointed_to, n);
        }
        if ((c & 0x3FFF) == 0 && !go_on(k, 90 + (int)((uint64_t)c * 10 / end), "Looking for lost clusters"))
            break;
    }
    if (pointed_to && r->lost_clusters && !r->cancelled)
        count_lost_chains(k, pointed_to);
    free(pointed_to);
}

// ------------------------------------------------------------------------------

bool dm_fat_check(dm_fat *v, const dm_chk_opts *o, dm_chk_result *r)
{
    static const dm_chk_opts k_none;
    if (!o)
        o = &k_none;
    memset(r, 0, sizeof(*r));
    checker k = { .v = v, .r = r, .cb = o->cb, .ctx = o->ctx };
    k.max_dirs = o->max_dirs ? o->max_dirs : 8192;
    k.max_entries = o->max_entries ? o->max_entries : 200000;
    uint32_t map_bytes = (v->num_clusters + 2 + 7) / 8;
    if (map_bytes <= (o->max_bitmap ? o->max_bitmap : 1024 * 1024))
        k.used = calloc(1, map_bytes);
    r->lost_checked = k.used != NULL;

    bool ok = check_folders(&k);
    free(k.dirs);
    if (!ok)
    {
        r->no_memory = true;
        free(k.used);
        return false;
    }
    bool complete = !r->cancelled && !r->truncated;
    dm_fat_usage usage;
    if (complete && k.used)
        find_lost(&k);
    else if (complete && dm_fat_count(v, &usage, NULL, NULL))
        r->bad_clusters = usage.bad_clusters;

    bool keep = o->keep_refmap && k.used && complete && !r->cancelled;
    if (o->keep_refmap)
        *o->keep_refmap = keep ? k.used : NULL;
    if (!keep)
        free(k.used);
    if (k.cb)
        k.cb(k.ctx, 100, "Done");
    return !r->cancelled;
}
