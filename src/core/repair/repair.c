// DS Medic - writes a repair: journal first, then sector by sector, each read
// back. A mistake puts everything back as it was. repair.h has the steps.
// SPDX-License-Identifier: MIT
#include "repair.h"
#include "journal.h"
#include "hash.h"
#include "lang.h"

#include <stdlib.h>
#include <string.h>

static bool progress(const dm_tx_opts *o, int pct, const char *what)
{
    if (o && o->cb)
        o->cb(o->ctx, pct, what); // writes cannot be cancelled half-way
    return true;
}

// Writes one sector and reads it back. tmp: 512-byte scratch.
static bool write_verify(const dm_blockdev *bd, uint32_t sector, const uint8_t *data, uint8_t *tmp, int attempts)
{
    for (int a = 0; a < attempts; a++)
    {
        if (!dm_bd_write(bd, sector, 1, data))
            continue;
        if (dm_bd_read(bd, sector, 1, tmp) && memcmp(tmp, data, 512) == 0)
            return true;
    }
    return false;
}

static int cmp_u32(const void *a, const void *b)
{
    uint32_t x = *(const uint32_t *)a, y = *(const uint32_t *)b;
    return x < y ? -1 : (x > y ? 1 : 0);
}

static dm_tx_result finish(dm_tx_report *r, dm_tx_result res)
{
    r->result = res;
    return res;
}

static bool failed(dm_tx_report *r, const char *why)
{
    dm_strlcpy(r->error, why, sizeof(r->error));
    return false;
}

// The same for one sector; why has a %lu for its number.
static bool failed_at(dm_tx_report *r, uint32_t sector, const char *why)
{
    phrase(r->error, sizeof(r->error), why, (unsigned long)sector);
    r->bad_sector = sector;
    return false;
}

// ---- a repair ------------------------------------------------------------------

typedef struct
{
    const dm_changeset *cs;
    const dm_tx_opts *o;
    dm_tx_report *r;
    uint32_t count;  // how many sectors really change
    uint32_t *which; // the change in cs for each of them, in the order of their numbers
    uint8_t *orig;   // what is in them now
    uint8_t *table;  // the journal's table: sector number and checksums of each
    uint8_t *tmp;    // room for one sector
} tx_job;

static const dm_cs_ent *change(const tx_job *j, uint32_t i)
{
    return &j->cs->e[j->which[i]];
}

static uint8_t *original(const tx_job *j, uint32_t i)
{
    return j->orig + (size_t)i * 512;
}

static uint32_t table_bytes(uint32_t count)
{
    return (count + 31) / 32 * 512; // whole sectors, 16 bytes for each entry
}

// Step 1: reads what is there now. Sectors that already hold the new data are left out.
static bool read_originals(tx_job *j)
{
    const dm_changeset *cs = j->cs;
    uint32_t *order = malloc(cs->n * 2 * sizeof(uint32_t)); // pairs: sector, number of the change
    if (!order)
        return failed(j->r, "Out of memory.");
    for (uint32_t i = 0; i < cs->n; i++)
    {
        order[i * 2] = cs->e[i].sector;
        order[i * 2 + 1] = i;
    }
    qsort(order, cs->n, 2 * sizeof(uint32_t), cmp_u32);

    bool ok = true;
    progress(j->o, 0, "Reading the current data");
    for (uint32_t i = 0; i < cs->n && ok; i++)
    {
        const dm_cs_ent *e = &cs->e[order[i * 2 + 1]];
        if (e->sector < j->o->min_sector || e->sector >= j->o->max_sector)
            ok = failed_at(j->r, e->sector, "Refused: sector %lu is outside the area this repair may change.");
        else if (!dm_bd_read(cs->bd, e->sector, 1, j->tmp))
            ok = failed_at(j->r, e->sector, "Read error at sector %lu.");
        else if (memcmp(j->tmp, e->data, 512) == 0)
            continue;
        else if (j->count == DM_J_MAX_ENTRIES)
        {
            phrase(j->r->error, sizeof(j->r->error), "Too many changes for one repair (more than %u sectors).",
                   DM_J_MAX_ENTRIES);
            ok = false;
        }
        else
        {
            memcpy(original(j, j->count), j->tmp, 512);
            j->which[j->count++] = order[i * 2 + 1];
        }
    }
    free(order);
    return ok;
}

// Step 2: writes the undo data to the card: every sector as it is and as it will be, the table, and the
// header last. Without a header, the rest counts for nothing.
static bool save_undo_data(const tx_job *j, uint32_t seq)
{
    const dm_tx_opts *o = j->o;
    progress(o, 5, "Saving undo data");
    for (uint32_t i = 0; i < j->count; i++)
    {
        const dm_cs_ent *e = change(j, i);
        uint8_t *t = j->table + i * 16;
        dm_wr32le(t, e->sector);
        dm_wr32le(t + 4, dm_crc32(original(j, i), 512));
        dm_wr32le(t + 8, dm_crc32(e->data, 512));
        dm_wr32le(t + 12, 1);
        if (!dm_j_write(o->js, J_SLOT_ORIG(i), original(j, i), 512) || !dm_j_write(o->js, J_SLOT_NEW(i), e->data, 512))
            return failed(j->r, "Could not save the undo data on the card.");
    }
    if (!dm_j_write(o->js, 512, j->table, table_bytes(j->count)))
        return failed(j->r, "Could not save the undo table on the card.");
    dm_jinfo ji = { .state = DM_J_ARMED,
                    .device = o->device,
                    .count = j->count,
                    .dev_sectors = j->cs->bd->num_sectors,
                    .fingerprint = o->fingerprint,
                    .time = o->time,
                    .seq = seq };
    dm_strlcpy(ji.title, o->title ? o->title : "", sizeof(ji.title));
    uint8_t header[512];
    dm_j_head_make(header, &ji, dm_crc32(j->table, j->count * 16));
    return dm_j_write(o->js, 0, header, 512) || failed(j->r, "Could not save the undo header on the card.");
}

// Step 3: reads all of it back. A repair that could not be undone must not begin.
static bool undo_data_readable(const tx_job *j)
{
    const dm_jstore *js = j->o->js;
    dm_jinfo ji;
    uint32_t table_crc, bytes = table_bytes(j->count);
    uint8_t *table = malloc(bytes);
    bool ok = table && dm_j_read(js, 0, j->tmp, 512) && dm_j_head_read(j->tmp, &ji, &table_crc) &&
              ji.count == j->count && dm_j_read(js, 512, table, bytes) && dm_crc32(table, j->count * 16) == table_crc;
    free(table);
    for (uint32_t i = 0; ok && i < j->count; i++)
        ok = dm_j_read(js, J_SLOT_ORIG(i), j->tmp, 512) && memcmp(j->tmp, original(j, i), 512) == 0 &&
             dm_j_read(js, J_SLOT_NEW(i), j->tmp, 512) && memcmp(j->tmp, change(j, i)->data, 512) == 0;
    return ok || failed(j->r, "The undo data could not be read back correctly from the card.");
}

// Step 4: writes each sector and reads it back. Returns how many were tried; r->written of them are right.
static uint32_t write_changes(tx_job *j)
{
    for (uint32_t i = 0; i < j->count; i++)
    {
        const dm_cs_ent *e = change(j, i);
        progress(j->o, 10 + (int)(i * 85 / j->count), "Writing and verifying");
        if (!write_verify(j->cs->bd, e->sector, e->data, j->tmp, 2))
        {
            failed_at(j->r, e->sector, "Writing sector %lu failed or did not verify.");
            return i + 1;
        }
        j->r->written++;
    }
    return j->count;
}

// Step 5, only when a write failed: puts the first n sectors back, the newest first. One that still holds its
// original data (the write never reached it) needs no write: a sector that refuses writes is not damaged.
static dm_tx_result roll_back(tx_job *j, uint32_t n)
{
    const dm_blockdev *bd = j->cs->bd;
    bool all_back = true;
    progress(j->o, 95, "Putting the original data back");
    while (n-- > 0)
    {
        uint32_t sector = change(j, n)->sector;
        if ((dm_bd_read(bd, sector, 1, j->tmp) && memcmp(j->tmp, original(j, n), 512) == 0) ||
            write_verify(bd, sector, original(j, n), j->tmp, 3))
            j->r->restored++;
        else
            all_back = false;
    }
    // If saving the state fails: after UNDONE, the next start finds nothing to undo, and instead of DAMAGED the
    // journal still says WRITING. Either way the next start does the right thing.
    dm_journal_set_state(j->o->js, all_back ? DM_J_UNDONE : DM_J_DAMAGED);
    return all_back ? DM_TX_ROLLED_BACK : DM_TX_DAMAGED;
}

static dm_tx_result apply(tx_job *j, uint32_t seq)
{
    const dm_jstore *js = j->o->js;
    if (!read_originals(j))
        return DM_TX_ABORTED;
    j->r->planned = j->count;
    if (j->count == 0)
        return DM_TX_NOCHANGE;
    if (!save_undo_data(j, seq))
        return DM_TX_ABORTED;
    // from WRITING on, the next start undoes a repair that was interrupted
    if (!undo_data_readable(j) ||
        (!dm_journal_set_state(js, DM_J_WRITING) && !failed(j->r, "Could not update the undo journal on the card.")))
    {
        dm_journal_set_state(js, DM_J_CLEAN);
        return DM_TX_ABORTED;
    }
    uint32_t tried = write_changes(j);
    if (j->r->written < j->count)
        return roll_back(j, tried);
    if (!dm_journal_set_state(js, DM_J_DONE))
    {
        failed(j->r, "Could not mark the repair as finished in the undo journal.");
        return roll_back(j, tried);
    }
    progress(j->o, 100, "Done");
    return DM_TX_OK;
}

dm_tx_result dm_tx_apply(const dm_changeset *cs, const dm_tx_opts *o, dm_tx_report *r)
{
    memset(r, 0, sizeof(*r));
    r->bad_sector = 0xFFFFFFFFu;
    dm_jinfo prev;
    const char *why = NULL;
    if (cs->failed)
        why = "Could not prepare the changes (read error or out of memory).";
    else if (!cs->bd || !cs->bd->write || !o || !o->js)
        why = "No undo journal or the device cannot be written.";
    else if (dm_journal_info(o->js, &prev) && dm_jstate_pending(prev.state))
        why = "An earlier interrupted repair must be undone first.";
    if (why)
    {
        failed(r, why);
        return finish(r, DM_TX_ABORTED);
    }
    if (cs->n == 0)
        return finish(r, DM_TX_NOCHANGE);

    uint32_t max = DM_MIN(cs->n, DM_J_MAX_ENTRIES);
    tx_job j = { .cs = cs, .o = o, .r = r };
    j.which = malloc(max * sizeof(uint32_t));
    j.orig = malloc((size_t)max * 512);
    j.table = calloc(DM_J_TABLE_SECTORS, 512);
    j.tmp = malloc(512);
    dm_tx_result res = DM_TX_ABORTED;
    if (j.which && j.orig && j.table && j.tmp)
        res = apply(&j, prev.valid ? prev.seq + 1 : 1);
    else
        failed(r, "Out of memory.");
    free(j.which);
    free(j.orig);
    free(j.table);
    free(j.tmp);
    return finish(r, res);
}

// ---- undoing an interrupted repair -----------------------------------------------

// What a sector holds that the repair wanted to change
enum
{
    U_ORIG, // what was there before
    U_NEW,  // what the repair wrote
    U_OTHER,
};

typedef struct
{
    const dm_blockdev *bd;
    const dm_jstore *js;
    dm_progress_fn cb;
    void *ctx;
    dm_tx_report *r;
    dm_jinfo ji;
    uint32_t table_crc;
    uint8_t *table; // as in tx_job
    uint8_t *holds; // U_... of each sector
    uint8_t *tmp;   // room for three sectors
} undo_job;

// Reads one sector's original data from the journal and checks it.
static bool read_original(const undo_job *j, uint32_t i, uint8_t *out)
{
    return dm_j_read(j->js, J_SLOT_ORIG(i), out, 512) && dm_crc32(out, 512) == dm_rd32le(j->table + i * 16 + 4);
}

// Compares each sector with the journal.
static bool look_at_sectors(undo_job *j)
{
    uint8_t *now = j->tmp, *before = j->tmp + 512, *after = j->tmp + 1024;
    uint32_t n = j->ji.count;
    if (!dm_j_read(j->js, 512, j->table, table_bytes(n)) || dm_crc32(j->table, n * 16) != j->table_crc)
        return failed(j->r, "The undo table is damaged.");
    for (uint32_t i = 0; i < n; i++)
    {
        const uint8_t *t = j->table + i * 16;
        uint32_t sector = dm_rd32le(t);
        if (j->cb)
            j->cb(j->ctx, (int)(i * 40 / n), "Checking the interrupted repair");
        if (!read_original(j, i, before) || !dm_j_read(j->js, J_SLOT_NEW(i), after, 512) ||
            dm_crc32(after, 512) != dm_rd32le(t + 8))
            return failed_at(j->r, sector, "Undo data for sector %lu is damaged.");
        if (!dm_bd_read(j->bd, sector, 1, now))
            return failed_at(j->r, sector, "Read error at sector %lu.");
        j->holds[i] = memcmp(now, before, 512) == 0 ? U_ORIG : memcmp(now, after, 512) == 0 ? U_NEW : U_OTHER;
        j->r->conflicts += j->holds[i] == U_OTHER;
    }
    return true;
}

// Sectors are written in order, and put back in the opposite order. So an interruption leaves new ones, then at
// most one that is neither, then original ones. Anything else was written later by something else.
static bool as_interrupted(const uint8_t *holds, uint32_t n)
{
    uint32_t i = 0;
    while (i < n && holds[i] == U_NEW)
        i++;
    i++; // the one at which it stopped
    while (i < n && holds[i] == U_ORIG)
        i++;
    return i >= n;
}

static bool all_original(const uint8_t *holds, uint32_t n)
{
    for (uint32_t i = 0; i < n; i++)
        if (holds[i] != U_ORIG)
            return false;
    return true;
}

// Puts back what is not original, the newest first. False: not everything could be.
static bool put_back(undo_job *j)
{
    dm_tx_report *r = j->r;
    uint8_t *before = j->tmp + 512;
    uint32_t n = j->ji.count;
    bool all = true;
    for (uint32_t i = n; i-- > 0;)
    {
        if (j->holds[i] == U_ORIG)
            continue;
        uint32_t sector = dm_rd32le(j->table + i * 16);
        if (j->cb)
            j->cb(j->ctx, 40 + (int)((n - i) * 60 / n), "Putting the original data back");
        if (read_original(j, i, before) && write_verify(j->bd, sector, before, j->tmp, 3))
        {
            r->restored++;
            continue;
        }
        all = false;
        if (r->bad_sector == 0xFFFFFFFFu)
            r->bad_sector = sector;
    }
    return all;
}

static dm_tx_result undo(undo_job *j)
{
    uint32_t n = j->ji.count;
    if (!look_at_sectors(j))
        return DM_TX_ABORTED;
    // DAMAGED is what is left when not everything could be put back: then any mix is possible
    if (j->ji.state != DM_J_DAMAGED && !as_interrupted(j->holds, n))
    {
        failed(j->r, "The data changed after the repair stopped, so it was not undone.");
        return DM_TX_ABORTED;
    }
    if (all_original(j->holds, n))
    {
        dm_journal_set_state(j->js, DM_J_UNDONE);
        return DM_TX_NOCHANGE;
    }
    j->r->planned = n;
    if (!dm_jstate_pending(j->ji.state) && !dm_journal_set_state(j->js, DM_J_WRITING))
    {
        failed(j->r, "Could not update the undo journal on the card.");
        return DM_TX_ABORTED;
    }
    if (!put_back(j))
    {
        dm_journal_set_state(j->js, DM_J_DAMAGED);
        failed(j->r, "Some sectors could not be put back.");
        return DM_TX_DAMAGED;
    }
    dm_journal_set_state(j->js, DM_J_UNDONE);
    return DM_TX_ROLLED_BACK;
}

dm_tx_result dm_tx_undo(const dm_blockdev *bd, const dm_jstore *js, uint32_t fingerprint, dm_progress_fn cb,
                        void *ctx, dm_tx_report *r)
{
    memset(r, 0, sizeof(*r));
    r->bad_sector = 0xFFFFFFFFu;
    undo_job j = { .bd = bd, .js = js, .cb = cb, .ctx = ctx, .r = r };
    dm_jinfo *ji = &j.ji;
    uint8_t header[512];
    if (!dm_j_read(js, 0, header, 512) || !dm_j_head_read(header, ji, &j.table_crc))
    {
        failed(r, "The undo journal cannot be read.");
        return finish(r, DM_TX_ABORTED);
    }
    if (ji->state == DM_J_CLEAN || ji->state == DM_J_ARMED || ji->state == DM_J_UNDONE || ji->count == 0)
    {
        // nothing was written, or it was put back already
        if (ji->state == DM_J_ARMED)
            dm_journal_set_state(js, DM_J_CLEAN);
        return finish(r, DM_TX_NOCHANGE);
    }
    const char *why = NULL;
    if (ji->fingerprint != fingerprint ||
        (bd && bd->num_sectors && ji->dev_sectors && ji->dev_sectors != bd->num_sectors))
        why = "The undo journal belongs to a different card or console.";
    else if (!bd || !bd->write)
        why = "The device cannot be written.";
    if (why)
    {
        failed(r, why);
        return finish(r, DM_TX_ABORTED);
    }
    j.table = malloc(table_bytes(ji->count));
    j.holds = malloc(ji->count);
    j.tmp = malloc(512 * 3);
    dm_tx_result res = DM_TX_ABORTED;
    if (j.table && j.holds && j.tmp)
        res = undo(&j);
    else
        failed(r, "Out of memory.");
    free(j.table);
    free(j.holds);
    free(j.tmp);
    return finish(r, res);
}
