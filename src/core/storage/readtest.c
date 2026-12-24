// DS Medic - Read Test (see readtest.h).
// SPDX-License-Identifier: MIT
#include "readtest.h"

#include <stdlib.h>
#include <string.h>

typedef struct
{
    const dm_blockdev *bd;
    dm_fat *v; // NULL: the card has no file system that DS Medic can read
    dm_progress_fn cb;
    void *ctx;
    dm_readtest *r;
    uint8_t *buf;
} reader;

static bool cluster_used(dm_fat *v, uint32_t c)
{
    uint32_t next = dm_fat_next(v, c, 0);
    return next != 0 && next != DM_FAT_BAD && next != DM_FAT_ERR;
}

// Does this sector hold a part of a file or a folder, or of the file system itself?
static bool sector_used(dm_fat *v, uint32_t lba)
{
    if (lba < v->data_lba)
        return lba >= v->part_lba;
    uint32_t c = 2 + (lba - v->data_lba) / v->sec_per_clus;
    return dm_fat_clus_ok(v, c) && cluster_used(v, c);
}

static bool go_on(reader *k, const char *what)
{
    dm_readtest *r = k->r;
    int percent = r->total ? (int)((uint64_t)DM_MIN(r->done, r->total) * 100 / r->total) : 0;
    r->stopped = k->cb && !k->cb(k->ctx, percent, what);
    r->gave_up = r->bad >= DM_READTEST_GIVE_UP;
    return !r->stopped && !r->gave_up;
}

// One sector at a time, after the block they are in could not be read.
static void read_alone(reader *k, uint32_t lba, uint32_t count)
{
    uint32_t bad = 0;
    for (uint32_t i = 0; i < count; i++)
        if (!dm_bd_read(k->bd, lba + i, 1, k->buf))
        {
            bad++;
            k->r->bad_used += k->v && sector_used(k->v, lba + i);
        }
    k->r->bad += bad;
    k->r->second_try += bad == 0;
}

static bool read_block(reader *k, uint32_t lba, uint32_t count)
{
    uint64_t start = dm_time_us();
    bool ok = dm_bd_read(k->bd, lba, count, k->buf);
    uint32_t us = (uint32_t)(dm_time_us() - start);
    k->r->us += us;
    k->r->longest_ms = DM_MAX(k->r->longest_ms, us / 1000);
    if (!ok)
        read_alone(k, lba, count);
    k->r->done += count;
    return go_on(k, k->r->bad ? "Bad sectors found, still reading..." : "Reading the card...");
}

// The sectors from first up to before end.
static bool read_range(reader *k, uint32_t first, uint32_t end)
{
    for (uint32_t lba = first; lba < end; lba += DM_READTEST_BLOCK)
        if (!read_block(k, lba, DM_MIN(end - lba, (uint32_t)DM_READTEST_BLOCK)))
            return false;
    return true;
}

// The file system's own part, then every cluster in use. Neighbours are read together.
static void read_used(reader *k)
{
    dm_fat *v = k->v;
    const uint32_t end = v->num_clusters + 2;
    bool go = read_range(k, v->part_lba, v->data_lba);
    for (uint32_t c = 2; go && c < end;)
    {
        uint32_t first = c;
        while (c < end && (c - first) * v->sec_per_clus < DM_READTEST_BLOCK && cluster_used(v, c))
            c++;
        if (c > first)
            go = read_range(k, dm_fat_clus_lba(v, first), dm_fat_clus_lba(v, c));
        else if ((c++ & 0x3FFF) == 0) // free. Long stretches of them take time, too
            go = go_on(k, NULL);
    }
}

// How many sectors there will be to read.
static bool plan(reader *k)
{
    dm_readtest *r = k->r;
    dm_fat_usage u;
    if (r->whole)
    {
        r->total = k->bd->num_sectors;
        r->to_fs_end = !r->total && k->v; // a flashcart's driver does not say how big the card is
        if (r->to_fs_end)
            r->total = k->v->part_lba + k->v->total_sectors;
        if (!r->total)
            dm_strlcpy(r->error, "The card does not say how big it is.", sizeof(r->error));
        return r->total != 0;
    }
    if (!dm_fat_count(k->v, &u, k->cb, k->ctx))
    {
        r->stopped = u.cancelled;
        if (!u.cancelled)
            dm_strlcpy(r->error, "The card's file table could not be read.", sizeof(r->error));
        return false;
    }
    r->total = k->v->data_lba - k->v->part_lba + u.used_clusters * k->v->sec_per_clus;
    return true;
}

bool dm_readtest_run(const dm_blockdev *bd, bool whole, dm_progress_fn cb, void *ctx, dm_readtest *r)
{
    memset(r, 0, sizeof(*r));
    r->whole = whole;
    dm_mbr mbr;
    dm_fat *v = malloc(sizeof(*v));
    reader k = { bd, NULL, cb, ctx, r, malloc(DM_READTEST_BLOCK * 512) };
    if (v && dm_fat_mount_auto(v, bd, &mbr) == DM_FAT_OK)
        k.v = v;
    if (!v || !k.buf)
        dm_strlcpy(r->error, "Not enough memory for this test.", sizeof(r->error));
    else if (!whole && !k.v)
        dm_strlcpy(r->error, "The card's file system could not be opened.", sizeof(r->error));
    else if (plan(&k))
    {
        if (whole)
            read_range(&k, 0, r->total);
        else
            read_used(&k);
        r->ran = r->done > 0;
    }
    free(k.buf);
    free(v);
    return r->ran;
}

uint32_t dm_readtest_speed(const dm_readtest *r)
{
    return r->us ? (uint32_t)((uint64_t)r->done * 512 * 1000000 / 1024 / r->us) : 0;
}

dm_status dm_readtest_status(const dm_readtest *r)
{
    if (!r->ran)
        return ST_SKIP;
    if (r->bad)
        return ST_FAIL;
    if (r->second_try)
        return ST_WARN;
    return r->stopped ? ST_INFO : ST_PASS;
}

void dm_readtest_report(const dm_readtest *r, dm_section *s)
{
    if (!r->ran)
        return;
    char done[16], total[16];
    dm_fmt_size(done, sizeof(done), (uint64_t)r->done * 512);
    dm_fmt_size(total, sizeof(total), (uint64_t)r->total * 512);
    sec_head(s, "Read Test");
    if (r->bad)
    {
        sec_fail(s, "%lu {1?sector|sectors} cannot be read, %lu of them in use", (unsigned long)r->bad,
                 (unsigned long)r->bad_used);
        sec_note(s, "The card is failing. Copy your files to a PC now, and use another card.");
    }
    else if (r->second_try)
        sec_warn(s, "%lu {1?place|places} could only be read the second time", (unsigned long)r->second_try);
    else if (!r->stopped)
        sec_pass(s, r->to_fs_end ? "Every sector up to the end of the file system could be read"
                    : r->whole   ? "Every sector of the card could be read"
                                 : "Everything in use could be read");
    if (r->done < r->total)
        sec_kv(s, ST_NONE, "Read", "%s of %s", done, total);
    else
        sec_kv(s, ST_NONE, "Read", "%s", done);
    sec_kv(s, ST_NONE, "Speed", "%lu KB/s, longest wait %lu ms", (unsigned long)dm_readtest_speed(r),
           (unsigned long)r->longest_ms);
}
