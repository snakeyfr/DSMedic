// DS Medic - fake card test. capacity.h says how it works.
// SPDX-License-Identifier: MIT
#include "capacity.h"
#include "storage.h"

#include <stdlib.h>
#include <string.h>

#define MAGIC 0x50434D44u // "DMCP"

typedef struct
{
    const dm_blockdev *bd;
    uint32_t salt;
    uint32_t *lba; // the places, from the end of the card to its beginning
    uint8_t *old;  // what was there: 512 bytes each
    uint32_t n;
    uint8_t buf[512], want[512];
} test;

// Each place gets its own data: a mark, its sector number, and numbers that depend on both.
static void pattern(const test *t, uint32_t lba, uint8_t out[512])
{
    uint32_t state = (lba * 2654435761u) ^ t->salt;
    dm_pattern_fill(out, 512, &state);
    dm_wr32le(out, MAGIC);
    dm_wr32le(out + 4, t->salt);
    dm_wr32le(out + 8, lba);
}

// The sector that the data in buf was written to, or 0 when it is none of ours.
static uint32_t whose(const test *t)
{
    return dm_rd32le(t->buf) == MAGIC && dm_rd32le(t->buf + 4) == t->salt ? dm_rd32le(t->buf + 8) : 0;
}

// The last free cluster of each part of the card, so that its very end is one of the places.
static bool find_places(test *t, dm_fat *v, uint32_t max, dm_progress_fn cb, void *ctx)
{
    const uint32_t parts = DM_MIN(max, v->num_clusters);
    for (uint32_t i = parts; i-- > 0;)
    {
        uint32_t lo = 2 + (uint32_t)((uint64_t)v->num_clusters * i / parts);
        for (uint32_t c = 2 + (uint32_t)((uint64_t)v->num_clusters * (i + 1) / parts); c-- > lo;)
            if (dm_fat_next(v, c, 0) == 0)
            {
                t->lba[t->n++] = dm_fat_clus_lba(v, c);
                break;
            }
        if (cb && !cb(ctx, (int)((parts - i) * 10 / parts), "Looking for free places"))
            return false;
    }
    return true;
}

// Does the card start again from the beginning? Then the data that was just written to lba is also at lba modulo the
// real size, which is a power of two. Reads only.
static uint32_t find_repeat(test *t, uint32_t lba)
{
    pattern(t, lba, t->want);
    for (uint32_t size = 2048; size && size <= lba; size <<= 1)
        if (t->bd->read(t->bd->ctx, lba % size, 1, t->buf) && memcmp(t->buf, t->want, 512) == 0)
            return size;
    return 0;
}

bool dm_capacity_test(const dm_blockdev *bd, uint32_t salt, dm_progress_fn cb, void *ctx, dm_capacity *c)
{
    memset(c, 0, sizeof(*c));
    test *t = calloc(1, sizeof(*t));
    dm_fat *v = malloc(sizeof(*v));
    uint32_t max = DM_CAP_PLACES, done = 0;
    bool stop = false;
    if (t)
        t->lba = malloc(max * sizeof(uint32_t));
    while (t && t->lba && !(t->old = malloc(max * 512)) && max > 128)
        max /= 2; // a DS has little memory
    if (!t || !v || !t->lba || !t->old)
    {
        dm_strlcpy(c->error, "Not enough memory.", sizeof(c->error));
        goto out;
    }
    if (dm_fat_mount_auto(v, bd, NULL) != DM_FAT_OK || !v->num_clusters)
    {
        dm_strlcpy(c->error, "The card's file system cannot be read.", sizeof(c->error));
        goto out;
    }
    t->bd = bd;
    t->salt = salt;
    stop = !find_places(t, v, max, cb, ctx);
    if (!stop && !t->n)
        dm_strlcpy(c->error, "The card has no free space.", sizeof(c->error));
    c->tested = v->part_lba + v->total_sectors;
    c->sectors = DM_MAX(bd->num_sectors, c->tested);
    c->first_lost = UINT32_MAX;

    // Write from the end to the beginning. A fake card may still have the last sectors in its buffer, and those should
    // not be the ones that it has no memory for.
    for (; done < t->n && !stop && !c->repeats; done++)
    {
        uint32_t lba = t->lba[done];
        if (!bd->read(bd->ctx, lba, 1, t->old + done * 512))
        {
            // cannot be read: nothing to put back
            c->lost++;
            t->lba[done] = 0;
            c->first_lost = DM_MIN(c->first_lost, lba);
            continue;
        }
        pattern(t, lba, t->want);
        (void)bd->write(bd->ctx, lba, 1, t->want); // a write that failed shows when it is read again
        if (done < 4)
            c->repeats = find_repeat(t, lba);
        stop = cb && !cb(ctx, 10 + (int)(done * 40 / t->n), "Writing to free places");
    }
    for (uint32_t i = 0; i < done && !stop && !c->repeats; i++)
    {
        uint32_t lba = t->lba[i];
        if (!lba)
            continue;
        pattern(t, lba, t->want);
        if (bd->read(bd->ctx, lba, 1, t->buf) && memcmp(t->buf, t->want, 512) == 0)
            c->last_good = DM_MAX(c->last_good, lba);
        else
        {
            uint32_t other = whose(t);
            if (other && other < lba) // written later, and it landed here
                c->repeats = lba - other;
            c->lost++;
            c->first_lost = DM_MIN(c->first_lost, lba);
        }
        stop = cb && !cb(ctx, 50 + (int)(i * 10 / done), "Reading them again");
    }
    // Put everything back, the last one first: where two places are the same memory, only this order is right.
    c->places = done;
    for (uint32_t i = done; i-- > 0;)
    {
        if (t->lba[i])
            (void)bd->write(bd->ctx, t->lba[i], 1, t->old + i * 512);
        if (cb)
            (void)cb(ctx, 60 + (int)((done - i) * 40 / done), "Putting everything back");
    }
    c->cancelled = stop;
    c->ran = !stop && !c->error[0];
out:
    if (t)
    {
        free(t->lba);
        free(t->old);
    }
    free(t);
    free(v);
    return c->ran;
}

bool dm_capacity_whole(const dm_capacity *c)
{
    return c->tested >= c->sectors / 20 * 19;
}

uint32_t dm_capacity_real(const dm_capacity *c)
{
    if (c->repeats)
        return c->repeats;
    // Everything above some point is lost and everything below it is fine. One lost place at the end may as well be a
    // bad spot.
    return c->lost > 1 && c->last_good && c->last_good < c->first_lost ? c->last_good : 0;
}

void dm_capacity_report(const dm_capacity *c, dm_section *s)
{
    if (!c->ran)
        return;
    char claims[24], real[24];
    dm_fmt_size(claims, sizeof(claims), (uint64_t)c->sectors * 512);
    dm_fmt_size(real, sizeof(real), (uint64_t)dm_capacity_real(c) * 512);
    sec_head(s, "Fake card test");
    if (dm_capacity_real(c))
        sec_fail(s, 60, "Fake card: it holds about %s, not %s", real, claims);
    else if (c->lost && c->lost == c->places)
    {
        sec_fail(s, 60, "The card keeps nothing that is written to it");
        sec_note(s, "It is worn out or write-protected. Copy your files to another card.");
    }
    else if (c->lost)
        sec_fail(s, 45, "%lu of %lu test {2?place|places} on the card lost {1?its|their} data", (unsigned long)c->lost,
                 (unsigned long)c->places);
    else if (c->places < DM_CAP_FEW)
        sec_info(s, "Not a fake card as far as tested: only %lu free {1?place|places}", (unsigned long)c->places);
    else if (!dm_capacity_whole(c))
    {
        char tested[24];
        dm_fmt_size(tested, sizeof(tested), (uint64_t)c->tested * 512);
        sec_pass(s, "The first %s are real: %lu places in it kept their data", tested, (unsigned long)c->places);
        sec_note(s, "The card says it has %s. The rest is not in use and was not tested.", claims);
    }
    else
        sec_pass(s, "Not a fake card: %lu places all over it kept their data", (unsigned long)c->places);
    if (dm_capacity_real(c))
        sec_note(s, "What is saved above that size is lost, or overwrites older files.");
}
