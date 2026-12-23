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

dm_tx_result dm_tx_apply(const dm_changeset *cs, const dm_tx_opts *o, dm_tx_report *r)
{
    memset(r, 0, sizeof(*r));
    r->bad_sector = 0xFFFFFFFFu;
    const dm_blockdev *bd = cs->bd;
    if (cs->failed)
    {
        dm_strlcpy(r->error, "Could not prepare the changes (read error or out of memory).", sizeof(r->error));
        return finish(r, DM_TX_ABORTED);
    }
    if (!bd || !bd->write || !o || !o->js)
    {
        dm_strlcpy(r->error, "No undo journal or the device cannot be written.", sizeof(r->error));
        return finish(r, DM_TX_ABORTED);
    }
    dm_jinfo prev;
    if (dm_journal_info(o->js, &prev) && dm_jstate_pending(prev.state))
    {
        dm_strlcpy(r->error, "An earlier interrupted repair must be undone first.", sizeof(r->error));
        return finish(r, DM_TX_ABORTED);
    }
    if (cs->n == 0)
        return finish(r, DM_TX_NOCHANGE);

    // Sort by sector (pairs: sector, index into cs->e).
    uint32_t *ord = (uint32_t *)malloc(cs->n * 2 * sizeof(uint32_t));
    uint8_t *orig = (uint8_t *)malloc((size_t)DM_MIN(cs->n, DM_J_MAX_ENTRIES) * 512);
    uint8_t *tbl = (uint8_t *)calloc(DM_J_TABLE_SECTORS, 512);
    uint32_t *map = (uint32_t *)malloc(DM_MIN(cs->n, DM_J_MAX_ENTRIES) * sizeof(uint32_t));
    uint8_t *tmp = (uint8_t *)malloc(1024);
    dm_tx_result res = DM_TX_ABORTED;
    uint32_t count = 0;
    if (!ord || !orig || !tbl || !map || !tmp)
    {
        dm_strlcpy(r->error, "Out of memory.", sizeof(r->error));
        goto out;
    }
    for (uint32_t i = 0; i < cs->n; i++)
    {
        ord[i * 2] = cs->e[i].sector;
        ord[i * 2 + 1] = i;
    }
    qsort(ord, cs->n, 2 * sizeof(uint32_t), cmp_u32);

    // 1. Read the originals; drop sectors that already hold the new data.
    progress(o, 0, "Reading the current data");
    for (uint32_t k = 0; k < cs->n; k++)
    {
        const dm_cs_ent *e = &cs->e[ord[k * 2 + 1]];
        if (e->sector < o->min_sector || e->sector >= o->max_sector)
        {
            phrase(r->error, sizeof(r->error), "Refused: sector %lu is outside the area this repair may change.",
                   (unsigned long)e->sector);
            r->bad_sector = e->sector;
            goto out;
        }
        if (!dm_bd_read(bd, e->sector, 1, tmp))
        {
            phrase(r->error, sizeof(r->error), "Read error at sector %lu.", (unsigned long)e->sector);
            r->bad_sector = e->sector;
            goto out;
        }
        if (memcmp(tmp, e->data, 512) == 0)
            continue;
        if (count == DM_J_MAX_ENTRIES)
        {
            phrase(r->error, sizeof(r->error), "Too many changes for one repair (more than %u sectors).",
                   DM_J_MAX_ENTRIES);
            goto out;
        }
        memcpy(orig + (size_t)count * 512, tmp, 512);
        map[count++] = ord[k * 2 + 1];
    }
    r->planned = count;
    if (count == 0)
    {
        res = DM_TX_NOCHANGE;
        goto out;
    }

    // 2. Save the undo data, then check that it can be read back.
    progress(o, 5, "Saving undo data");
    for (uint32_t i = 0; i < count; i++)
    {
        const dm_cs_ent *e = &cs->e[map[i]];
        uint8_t *t = tbl + i * 16;
        dm_wr32le(t, e->sector);
        dm_wr32le(t + 4, dm_crc32(orig + (size_t)i * 512, 512));
        dm_wr32le(t + 8, dm_crc32(e->data, 512));
        dm_wr32le(t + 12, 1);
        if (!dm_j_write(o->js, J_SLOT_ORIG(i), orig + (size_t)i * 512, 512) || !dm_j_write(o->js, J_SLOT_NEW(i), e->data, 512))
        {
            dm_strlcpy(r->error, "Could not save the undo data on the card.", sizeof(r->error));
            goto out;
        }
    }
    uint32_t tsec = (count + 31) / 32;
    if (!dm_j_write(o->js, 512, tbl, tsec * 512))
    {
        dm_strlcpy(r->error, "Could not save the undo table on the card.", sizeof(r->error));
        goto out;
    }
    dm_jinfo ji;
    memset(&ji, 0, sizeof(ji));
    ji.state = DM_J_ARMED;
    ji.device = o->device;
    ji.count = count;
    ji.dev_sectors = bd->num_sectors;
    ji.fingerprint = o->fingerprint;
    ji.time = o->time;
    ji.seq = prev.valid ? prev.seq + 1 : 1;
    dm_strlcpy(ji.title, o->title ? o->title : "", sizeof(ji.title));
    uint8_t hdr[512];
    dm_j_head_make(hdr, &ji, dm_crc32(tbl, count * 16));
    if (!dm_j_write(o->js, 0, hdr, 512))
    {
        dm_strlcpy(r->error, "Could not save the undo header on the card.", sizeof(r->error));
        goto out;
    }
    // verify everything that an undo would need
    {
        dm_jinfo chk;
        uint32_t tcrc;
        uint8_t *tb2 = (uint8_t *)malloc(tsec * 512);
        bool ok = tb2 && dm_j_read(o->js, 0, tmp, 512) && dm_j_head_read(tmp, &chk, &tcrc) && chk.count == count &&
                  dm_j_read(o->js, 512, tb2, tsec * 512) && dm_crc32(tb2, count * 16) == tcrc;
        free(tb2);
        for (uint32_t i = 0; ok && i < count; i++)
        {
            const dm_cs_ent *e = &cs->e[map[i]];
            ok = dm_j_read(o->js, J_SLOT_ORIG(i), tmp, 512) && memcmp(tmp, orig + (size_t)i * 512, 512) == 0 &&
                 dm_j_read(o->js, J_SLOT_NEW(i), tmp + 512, 512) && memcmp(tmp + 512, e->data, 512) == 0;
        }
        if (!ok)
        {
            dm_strlcpy(r->error, "The undo data could not be read back correctly from the card.", sizeof(r->error));
            dm_journal_set_state(o->js, DM_J_CLEAN);
            goto out;
        }
    }

    // 3. Arm: from here on an interruption is undone at the next start.
    if (!dm_journal_set_state(o->js, DM_J_WRITING))
    {
        dm_strlcpy(r->error, "Could not update the undo journal on the card.", sizeof(r->error));
        dm_journal_set_state(o->js, DM_J_CLEAN);
        goto out;
    }

    // 4. Write and verify every sector.
    int32_t failed_at = -1;
    for (uint32_t i = 0; i < count; i++)
    {
        const dm_cs_ent *e = &cs->e[map[i]];
        progress(o, 10 + (int)(i * 85 / count), "Writing and verifying");
        if (!write_verify(bd, e->sector, e->data, tmp, 2))
        {
            failed_at = (int32_t)i;
            r->bad_sector = e->sector;
            phrase(r->error, sizeof(r->error), "Writing sector %lu failed or did not verify.",
                   (unsigned long)e->sector);
            break;
        }
        r->written++;
    }
    if (failed_at < 0 && !dm_journal_set_state(o->js, DM_J_DONE))
    {
        failed_at = (int32_t)count - 1;
        dm_strlcpy(r->error, "Could not mark the repair as finished in the undo journal.", sizeof(r->error));
    }
    if (failed_at < 0)
    {
        progress(o, 100, "Done");
        res = DM_TX_OK;
        goto out;
    }

    // 5. Roll back: newest first, every sector up to the failing one. A
    // sector that still holds its original data (the write never reached
    // it) needs no write: a sector that refuses writes is not "damaged".
    progress(o, 95, "Putting the original data back");
    bool all_back = true;
    for (int32_t i = failed_at; i >= 0; i--)
    {
        const dm_cs_ent *e = &cs->e[map[i]];
        const uint8_t *o0 = orig + (size_t)i * 512;
        if ((dm_bd_read(bd, e->sector, 1, tmp) && memcmp(tmp, o0, 512) == 0) || write_verify(bd, e->sector, o0, tmp, 3))
            r->restored++;
        else
            all_back = false;
    }
    if (all_back)
    {
        dm_journal_set_state(o->js, DM_J_UNDONE); // if this fails the start-up check finds nothing to undo
        res = DM_TX_ROLLED_BACK;
    }
    else
    {
        // The next start tries again (if this fails the journal stays WRITING).
        dm_journal_set_state(o->js, DM_J_DAMAGED);
        res = DM_TX_DAMAGED;
    }

out:
    free(ord);
    free(orig);
    free(tbl);
    free(map);
    free(tmp);
    return finish(r, res);
}

enum
{
    U_ORIG = 0,
    U_NEW = 1,
    U_OTHER = 2,
};

dm_tx_result dm_tx_undo(const dm_blockdev *bd, const dm_jstore *js, uint32_t fingerprint, dm_progress_fn cb,
                        void *ctx, dm_tx_report *r)
{
    memset(r, 0, sizeof(*r));
    r->bad_sector = 0xFFFFFFFFu;
    uint8_t h[512];
    dm_jinfo ji;
    uint32_t tcrc = 0;
    if (!dm_j_read(js, 0, h, 512) || !dm_j_head_read(h, &ji, &tcrc))
    {
        dm_strlcpy(r->error, "The undo journal cannot be read.", sizeof(r->error));
        return finish(r, DM_TX_ABORTED);
    }
    if (ji.state == DM_J_CLEAN || ji.state == DM_J_ARMED || ji.state == DM_J_UNDONE || ji.count == 0)
    {
        // Nothing was written (or it was already put back).
        if (ji.state == DM_J_ARMED)
            dm_journal_set_state(js, DM_J_CLEAN);
        return finish(r, DM_TX_NOCHANGE);
    }
    if (ji.fingerprint != fingerprint || (bd && bd->num_sectors && ji.dev_sectors && ji.dev_sectors != bd->num_sectors))
    {
        dm_strlcpy(r->error, "The undo journal belongs to a different card or console.", sizeof(r->error));
        return finish(r, DM_TX_ABORTED);
    }
    if (!bd || !bd->write)
    {
        dm_strlcpy(r->error, "The device cannot be written.", sizeof(r->error));
        return finish(r, DM_TX_ABORTED);
    }
    uint32_t n = ji.count, tsec = (n + 31) / 32;
    uint8_t *tbl = (uint8_t *)malloc(tsec * 512);
    uint8_t *st = (uint8_t *)malloc(n);
    uint8_t *buf = (uint8_t *)malloc(512 * 3);
    dm_tx_result res = DM_TX_ABORTED;
    if (!tbl || !st || !buf)
    {
        dm_strlcpy(r->error, "Out of memory.", sizeof(r->error));
        goto out;
    }
    if (!dm_j_read(js, 512, tbl, tsec * 512) || dm_crc32(tbl, n * 16) != tcrc)
    {
        dm_strlcpy(r->error, "The undo table is damaged.", sizeof(r->error));
        goto out;
    }
    uint8_t *cur = buf, *ori = buf + 512, *nw = buf + 1024;
    // Classify each sector: still original, already new, or something else.
    for (uint32_t i = 0; i < n; i++)
    {
        const uint8_t *t = tbl + i * 16;
        uint32_t sec = dm_rd32le(t);
        if (cb)
            cb(ctx, (int)(i * 40 / n), "Checking the interrupted repair");
        if (!dm_j_read(js, J_SLOT_ORIG(i), ori, 512) || dm_crc32(ori, 512) != dm_rd32le(t + 4) ||
            !dm_j_read(js, J_SLOT_NEW(i), nw, 512) || dm_crc32(nw, 512) != dm_rd32le(t + 8))
        {
            phrase(r->error, sizeof(r->error), "Undo data for sector %lu is damaged.", (unsigned long)sec);
            r->bad_sector = sec;
            goto out;
        }
        if (!dm_bd_read(bd, sec, 1, cur))
        {
            phrase(r->error, sizeof(r->error), "Read error at sector %lu.", (unsigned long)sec);
            r->bad_sector = sec;
            goto out;
        }
        st[i] = memcmp(cur, ori, 512) == 0 ? U_ORIG : (memcmp(cur, nw, 512) == 0 ? U_NEW : U_OTHER);
        if (st[i] == U_OTHER)
            r->conflicts++;
    }
    // An interrupted write (or an interrupted undo, which runs newest first)
    // leaves NEW... (one unknown) ...ORIG. Anything else means the device was
    // changed afterwards: leave it alone. After a rollback that could not put
    // everything back, any mix is expected: put back what is not original.
    if (ji.state != DM_J_DAMAGED)
    {
        uint32_t k = 0;
        while (k < n && st[k] == U_NEW)
            k++;
        uint32_t j = k + 1;
        while (j < n && st[j] == U_ORIG)
            j++;
        if (k < n && j < n)
        {
            dm_strlcpy(r->error, "The data changed after the repair stopped, so it was not undone.",
                       sizeof(r->error));
            goto out;
        }
    }
    bool need = false;
    for (uint32_t i = 0; i < n; i++)
        if (st[i] != U_ORIG)
            need = true;
    if (!need)
    {
        dm_journal_set_state(js, DM_J_UNDONE);
        res = DM_TX_NOCHANGE;
        goto out;
    }
    r->planned = n;
    if (!dm_jstate_pending(ji.state) && !dm_journal_set_state(js, DM_J_WRITING))
    {
        dm_strlcpy(r->error, "Could not update the undo journal on the card.", sizeof(r->error));
        goto out;
    }
    bool all_back = true;
    for (int32_t i = (int32_t)n - 1; i >= 0; i--)
    {
        if (st[i] == U_ORIG)
            continue;
        const uint8_t *t = tbl + i * 16;
        uint32_t sec = dm_rd32le(t);
        if (cb)
            cb(ctx, 40 + (int)((n - (uint32_t)i) * 60 / n), "Putting the original data back");
        if (!dm_j_read(js, J_SLOT_ORIG((uint32_t)i), ori, 512) || dm_crc32(ori, 512) != dm_rd32le(t + 4) ||
            !write_verify(bd, sec, ori, cur, 3))
        {
            all_back = false;
            if (r->bad_sector == 0xFFFFFFFFu)
                r->bad_sector = sec;
            continue;
        }
        r->restored++;
    }
    if (all_back)
    {
        dm_journal_set_state(js, DM_J_UNDONE);
        res = DM_TX_ROLLED_BACK;
    }
    else
    {
        dm_journal_set_state(js, DM_J_DAMAGED);
        dm_strlcpy(r->error, "Some sectors could not be put back.", sizeof(r->error));
        res = DM_TX_DAMAGED;
    }
out:
    free(tbl);
    free(st);
    free(buf);
    return finish(r, res);
}
