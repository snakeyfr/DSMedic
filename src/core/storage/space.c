// DS Medic - Card Space (see space.h).
// SPDX-License-Identifier: MIT
#include "space.h"

#include <stdlib.h>
#include <string.h>

#define FOLDERS_MAX 20000 // on a damaged card, folders can lead round in circles

typedef struct
{
    dm_fat *v;
    dm_space *out;
    dm_progress_fn cb;
    void *ctx;
    uint32_t *todo; // folders that are still to be read: the clusters where they start
    uint32_t n, room;
    uint32_t folders; // read so far
    bool stopped;
} adder;

static bool remember_folder(adder *a, uint32_t cluster)
{
    if (a->n == a->room)
    {
        uint32_t room = a->room ? a->room * 2 : 64;
        uint32_t *more = realloc(a->todo, room * sizeof(*more));
        if (!more)
            return false;
        a->todo = more;
        a->room = room;
    }
    a->todo[a->n++] = cluster;
    return true;
}

static uint64_t room_of(const dm_fat *v, uint32_t size)
{
    return ((uint64_t)size + v->cluster_bytes - 1) / v->cluster_bytes * v->cluster_bytes;
}

// Every folder has these two: itself, and the one that it is in.
static bool is_dots(const dm_fat_dirent *e)
{
    return !strcmp(e->name, ".") || !strcmp(e->name, "..");
}

// Adds the files of one folder to it, and remembers the folders in it for later.
static void read_folder(adder *a, uint32_t cluster, dm_space_item *it)
{
    dm_fat_dir d;
    dm_fat_dirent e;
    int got = -1;
    if (dm_fat_opendir(a->v, cluster, &d))
        while ((got = dm_fat_readdir(&d, &e)) == 1)
        {
            if (!(e.attr & DM_ATTR_DIR))
            {
                it->files++;
                it->bytes += room_of(a->v, e.size);
            }
            else if (!is_dots(&e) && (!dm_fat_clus_ok(a->v, e.cluster) || !remember_folder(a, e.cluster)))
                a->out->incomplete = true;
        }
    if (got < 0)
        a->out->incomplete = true;
}

// A folder and everything below it.
static void read_tree(adder *a, dm_space_item *it)
{
    a->n = 0;
    if (!dm_fat_clus_ok(a->v, it->cluster) || !remember_folder(a, it->cluster))
        a->out->incomplete = true;
    while (a->n && !a->stopped)
    {
        if (a->folders++ == FOLDERS_MAX)
        {
            a->out->incomplete = true;
            return;
        }
        read_folder(a, a->todo[--a->n], it);
        a->stopped = a->cb && !a->cb(a->ctx, -1, "Adding up the files...");
    }
}

// Into the list, at its place by size. When the list is full, the smallest one goes.
static void insert(dm_space *o, const dm_space_item *it)
{
    o->files += it->files;
    o->bytes += it->bytes;
    int at = o->n;
    while (at > 0 && o->item[at - 1].bytes < it->bytes)
        at--;
    if (o->n == DM_SPACE_ITEMS)
    {
        o->more++;
        if (at == DM_SPACE_ITEMS)
            return;
        o->n--;
    }
    memmove(&o->item[at + 1], &o->item[at], (size_t)(o->n - at) * sizeof(o->item[0]));
    o->item[at] = *it;
    o->n++;
}

bool dm_space_folder(dm_fat *v, uint32_t cluster, dm_progress_fn cb, void *ctx, dm_space *out)
{
    adder a = { .v = v, .out = out, .cb = cb, .ctx = ctx };
    dm_fat_dir d;
    dm_fat_dirent e;
    int got = -1;
    memset(out, 0, sizeof(*out));
    if (dm_fat_opendir(v, cluster, &d))
        while (!a.stopped && (got = dm_fat_readdir(&d, &e)) == 1)
        {
            if (is_dots(&e))
                continue;
            dm_space_item it = { .dir = (e.attr & DM_ATTR_DIR) != 0, .cluster = e.cluster };
            dm_strlcpy(it.name, e.name, sizeof(it.name));
            if (it.dir)
                read_tree(&a, &it);
            else
            {
                it.files = 1;
                it.bytes = room_of(v, e.size);
            }
            insert(out, &it);
        }
    if (got < 0)
        out->incomplete = true;
    free(a.todo);
    return !a.stopped;
}
