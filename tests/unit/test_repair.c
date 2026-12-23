// DS Medic - unit tests: the repair engine. Change sets, the undo journal, verified writes, rollback, and power cuts at every
// point.
// SPDX-License-Identifier: MIT
#include <stdlib.h>

#include "rig.h"

static const uint32_t k_secs[4] = { 3000, 3001, 5000, 7000 };

// ---------------------------------------------------------------------------
// change sets

static void test_cs_fat_entries(void)
{
    static const char *const imgs[] = { "fat12.img", "fat16.img", "fat32_small.img" };
    for (unsigned t = 0; t < DM_ARRAY_LEN(imgs); t++)
    {
        rig r;
        if (!rig_open(&r, imgs[t], false))
        {
            CHECK(0);
            continue;
        }
        dm_fat *v = rig_mount(&r, 0, 0);
        dm_changeset cs;
        dm_cs_init(&cs, &r.bd);
        uint32_t last = v->num_clusters + 1;
        bool same = true;
        for (uint32_t c = 2; c <= DM_MIN(last, 700u); c++)
            same &= dm_cs_fat_get(&cs, v, 0, c) == dm_fat_next(v, c, 0);
        CHECK(same);
        // a free cluster; on FAT12 one whose entry straddles two sectors
        uint32_t a = 0;
        for (int pass = 0; pass < 2 && !a; pass++)
            for (uint32_t c = 3; c < last && !a; c++)
                if (dm_fat_next(v, c, 0) == 0 &&
                    (pass == 1 || v->type != DM_FS_FAT12 || (c + c / 2) % 512 == 511))
                    a = c;
        CHECK(a != 0);
        uint32_t prev = dm_cs_fat_get(&cs, v, 0, a - 1), next = dm_cs_fat_get(&cs, v, 0, a + 1);
        CHECK(dm_cs_fat_set(&cs, v, -1, a, 0x123));
        CHECK_EQ(dm_cs_fat_get(&cs, v, 0, a), 0x123);
        CHECK_EQ(dm_cs_fat_get(&cs, v, 1, a), 0x123);
        CHECK_EQ(dm_cs_fat_get(&cs, v, 0, a - 1), prev);
        CHECK_EQ(dm_cs_fat_get(&cs, v, 0, a + 1), next);
        CHECK(dm_cs_fat_set(&cs, v, 0, a, DM_FAT_EOC));
        CHECK_EQ(dm_cs_fat_get(&cs, v, 0, a), DM_FAT_EOC);
        CHECK_EQ(dm_cs_fat_get(&cs, v, 1, a), 0x123);
        CHECK(!cs.failed);
        CHECK(!dm_cs_fat_set(&cs, v, -1, 0, 0));
        CHECK(!dm_cs_fat_set(&cs, v, -1, 1, 0));
        CHECK(!dm_cs_fat_set(&cs, v, -1, last + 1, 0));
        // written through a transaction, the volume reads the new entries
        dm_tx_report rep;
        CHECK_EQ(rig_apply(&r, &cs, v, DM_DEV_CARD, &rep), DM_TX_OK);
        v = rig_remount(&r, v);
        CHECK_EQ(dm_fat_next(v, a, 0), DM_FAT_EOC);
        CHECK_EQ(dm_fat_next(v, a, 1), 0x123);
        CHECK_EQ(dm_fat_next(v, a - 1, 0), prev);
        CHECK_EQ(rig_undo(&r, &rep), DM_TX_ROLLED_BACK);
        CHECK(rig_pristine(&r));
        dm_cs_free(&cs);
        free(v);
        rig_close(&r);
    }
}

// ---------------------------------------------------------------------------
// transactions

static void test_tx_apply_undo(void)
{
    rig r;
    if (!rig_open(&r, "fat16.img", true))
    {
        CHECK(0);
        return;
    }
    CHECK_EQ(rig_jstate(&r), DM_J_CLEAN);
    dm_changeset cs;
    rig_plan(&r, &cs, k_secs, 3);
    dm_tx_report rep;
    CHECK_EQ(rig_apply(&r, &cs, NULL, DM_DEV_CARD, &rep), DM_TX_OK);
    CHECK_EQ(rep.planned, 3);
    CHECK_EQ(rep.written, 3);
    CHECK(rig_holds_plan(&r, &cs));
    dm_jinfo ji;
    CHECK(dm_journal_info(&r.js, &ji) && ji.valid);
    CHECK_EQ(ji.state, DM_J_DONE);
    CHECK_EQ(ji.count, 3);
    CHECK_EQ(ji.device, DM_DEV_CARD);
    CHECK_EQ(ji.fingerprint, 0xC0FFEEu);
    CHECK_STR(ji.title, "unit test");
    CHECK_STR(dm_jstate_name(ji.state), dm_jstate_name(DM_J_DONE));

    // the same plan again: nothing to write
    uint32_t w = r.cow.writes;
    CHECK_EQ(rig_apply(&r, &cs, NULL, DM_DEV_CARD, &rep), DM_TX_NOCHANGE);
    CHECK_EQ(r.cow.writes, w);

    // the journal of another device is refused
    CHECK_EQ(dm_tx_undo(&r.bd, &r.js, 0x1234u, NULL, NULL, &rep), DM_TX_ABORTED);
    CHECK(strstr(rep.error, "different") != NULL);
    CHECK_EQ(r.cow.writes, w);
    CHECK(rig_holds_plan(&r, &cs));

    // undo puts back every original, byte for byte
    CHECK_EQ(rig_undo(&r, &rep), DM_TX_ROLLED_BACK);
    CHECK_EQ(rep.restored, 3);
    CHECK(rig_pristine(&r));
    CHECK_EQ(rig_jstate(&r), DM_J_UNDONE);
    CHECK_EQ(rig_undo(&r, &rep), DM_TX_NOCHANGE);
    CHECK(rig_pristine(&r));

    // a second transaction gets the next sequence number
    CHECK_EQ(rig_apply(&r, &cs, NULL, DM_DEV_CARD, &rep), DM_TX_OK);
    dm_jinfo j2;
    CHECK(dm_journal_info(&r.js, &j2) && j2.seq == ji.seq + 1);
    dm_cs_free(&cs);
    rig_close(&r);
}

static void test_tx_refusals(void)
{
    rig r;
    if (!rig_open(&r, "fat16.img", true))
    {
        CHECK(0);
        return;
    }
    dm_tx_report rep;
    dm_changeset cs;

    // outside the allowed area: nothing is written, not even the journal
    uint32_t s0[1] = { 0 };
    rig_plan(&r, &cs, s0, 1);
    CHECK_EQ(rig_apply(&r, &cs, NULL, DM_DEV_CARD, &rep), DM_TX_ABORTED);
    CHECK(strstr(rep.error, "outside") != NULL);
    CHECK_EQ(rep.bad_sector, 0);
    CHECK_EQ(r.cow.writes, 0);
    CHECK_EQ(r.jwrites, 0);
    dm_cs_free(&cs);

    // a plan that changes nothing
    dm_cs_init(&cs, &r.bd);
    CHECK(dm_cs_sector(&cs, 4000) != NULL);
    CHECK_EQ(rig_apply(&r, &cs, NULL, DM_DEV_CARD, &rep), DM_TX_NOCHANGE);
    CHECK_EQ(r.cow.writes + r.jwrites, 0);
    dm_cs_free(&cs);

    // more sectors than the journal can hold
    dm_cs_init(&cs, &r.bd);
    for (uint32_t s = 0; s <= DM_J_MAX_ENTRIES; s++)
    {
        uint8_t *d = dm_cs_sector(&cs, 10000 + s);
        if (d)
            d[0] ^= 1;
    }
    CHECK_EQ(rig_apply(&r, &cs, NULL, DM_DEV_CARD, &rep), DM_TX_ABORTED);
    CHECK(strstr(rep.error, "Too many") != NULL);
    CHECK_EQ(r.cow.writes, 0);
    dm_cs_free(&cs);

    // a read-only device
    dm_blockdev ro = r.bd;
    ro.write = NULL;
    dm_cs_init(&cs, &ro);
    uint8_t *d = dm_cs_sector(&cs, 4000);
    if (d)
        d[0] ^= 1;
    CHECK_EQ(dm_tx_apply(&cs, &(dm_tx_opts){ .js = &r.js, .max_sector = 0xFFFFFFFFu, .min_sector = 1 }, &rep),
             DM_TX_ABORTED);
    CHECK_EQ(r.cow.writes, 0);
    dm_cs_free(&cs);

    // an interrupted repair blocks new ones until it is undone
    rig_plan(&r, &cs, k_secs, 4);
    r.cow.cut_at = 2;
    CHECK(rig_apply(&r, &cs, NULL, DM_DEV_CARD, &rep) != DM_TX_OK);
    rig_power_on(&r);
    CHECK_EQ(rig_jstate(&r), DM_J_WRITING);
    uint32_t w = r.cow.writes;
    CHECK_EQ(rig_apply(&r, &cs, NULL, DM_DEV_CARD, &rep), DM_TX_ABORTED);
    CHECK(strstr(rep.error, "undone first") != NULL);
    CHECK_EQ(r.cow.writes, w);

    // damaged undo data: the undo refuses and writes nothing
    uint8_t keep;
    uint32_t slot0 = (1u + DM_J_TABLE_SECTORS) * 512u;
    keep = r.jmem[slot0 + 9];
    r.jmem[slot0 + 9] ^= 0xFF;
    CHECK_EQ(rig_undo(&r, &rep), DM_TX_ABORTED);
    CHECK(strstr(rep.error, "damaged") != NULL);
    CHECK_EQ(r.cow.writes, w);
    r.jmem[slot0 + 9] = keep;

    // something else changed the device after the interruption: left alone
    uint8_t junk[16] = "changed by a PC";
    rig_poke(&r, k_secs[3], 0, junk, sizeof(junk));
    CHECK_EQ(rig_undo(&r, &rep), DM_TX_ABORTED);
    CHECK(strstr(rep.error, "changed") != NULL);
    CHECK_EQ(rep.conflicts, 1);
    CHECK_EQ(r.cow.writes, w);
    dm_cs_free(&cs);
    rig_close(&r);
}

static void test_tx_write_errors(void)
{
    rig r;
    if (!rig_open(&r, "fat16.img", true))
    {
        CHECK(0);
        return;
    }
    dm_tx_report rep;
    dm_changeset cs;
    rig_plan(&r, &cs, k_secs, 4);

    // a sector that refuses every write: the earlier ones are put back
    r.cow.fail_lba[0] = k_secs[2];
    r.cow.nfail = 1;
    CHECK_EQ(rig_apply(&r, &cs, NULL, DM_DEV_CARD, &rep), DM_TX_ROLLED_BACK);
    CHECK_EQ(rep.written, 2);
    CHECK_EQ(rep.bad_sector, k_secs[2]);
    CHECK(rig_pristine(&r));
    CHECK_EQ(rig_jstate(&r), DM_J_UNDONE);
    rig_power_on(&r);

    // a write that lands damaged (twice: the retry too) is caught by the read-back
    rig_reset(&r);
    r.cow.corrupt_lba = k_secs[3];
    r.cow.corrupt_left = 2;
    CHECK_EQ(rig_apply(&r, &cs, NULL, DM_DEV_CARD, &rep), DM_TX_ROLLED_BACK);
    CHECK_EQ(rep.bad_sector, k_secs[3]);
    CHECK(rig_pristine(&r));
    rig_power_on(&r);

    // one damaged write is retried and the repair still succeeds
    rig_reset(&r);
    r.cow.corrupt_lba = k_secs[1];
    r.cow.corrupt_left = 1;
    CHECK_EQ(rig_apply(&r, &cs, NULL, DM_DEV_CARD, &rep), DM_TX_OK);
    CHECK(rig_holds_plan(&r, &cs));
    rig_power_on(&r);

    // the rollback itself fails half-way: DAMAGED, with the sectors in a mix
    // (new, original, new, original) that no interrupted write leaves behind
    rig_reset(&r);
    r.cow.fail_lba[0] = k_secs[0];
    r.cow.fail_lba[1] = k_secs[2];
    r.cow.fail_lba[2] = k_secs[3];
    r.cow.nfail = 3;
    r.cow.fail_from = 4;
    CHECK_EQ(rig_apply(&r, &cs, NULL, DM_DEV_CARD, &rep), DM_TX_DAMAGED);
    CHECK_EQ(rig_jstate(&r), DM_J_DAMAGED);
    CHECK(dm_jstate_pending(DM_J_DAMAGED));
    rig_power_on(&r);
    // a WRITING journal would refuse such a mix...
    CHECK(dm_journal_set_state(&r.js, DM_J_WRITING));
    uint32_t w = r.cow.writes;
    CHECK_EQ(rig_undo(&r, &rep), DM_TX_ABORTED);
    CHECK_EQ(r.cow.writes, w);
    // ...but after a failed rollback it is expected, and the retry puts everything back
    CHECK(dm_journal_set_state(&r.js, DM_J_DAMAGED));
    CHECK_EQ(rig_undo(&r, &rep), DM_TX_ROLLED_BACK);
    CHECK_EQ(rep.restored, 2);
    CHECK(rig_pristine(&r));
    CHECK_EQ(rig_jstate(&r), DM_J_UNDONE);

    // an undo that fails again keeps the journal DAMAGED for the next start
    rig_reset(&r);
    r.cow.fail_lba[0] = k_secs[1];
    r.cow.fail_lba[1] = k_secs[3];
    r.cow.nfail = 2;
    r.cow.fail_from = 3;
    CHECK_EQ(rig_apply(&r, &cs, NULL, DM_DEV_CARD, &rep), DM_TX_DAMAGED);
    CHECK_EQ(rig_undo(&r, &rep), DM_TX_DAMAGED);
    CHECK_EQ(rig_jstate(&r), DM_J_DAMAGED);
    rig_power_on(&r);
    CHECK_EQ(rig_undo(&r, &rep), DM_TX_ROLLED_BACK);
    CHECK(rig_pristine(&r));
    dm_cs_free(&cs);
    rig_close(&r);
}

// The power fails at every possible moment: while the undo data is saved,
// during every device write (with and without a torn sector) and during the
// undo itself. Afterwards the device must be exactly as before, or (when the
// repair was already recorded as finished) exactly as planned.
static void test_tx_power_cuts(void)
{
    rig r;
    if (!rig_open(&r, "fat16.img", true))
    {
        CHECK(0);
        return;
    }
    dm_tx_report rep;
    dm_changeset cs;
    rig_plan(&r, &cs, k_secs, 4);
    CHECK_EQ(rig_apply(&r, &cs, NULL, DM_DEV_CARD, &rep), DM_TX_OK);
    uint32_t jtotal = r.jwrites, dtotal = r.cow.writes;
    CHECK_EQ(dtotal, 4);

    int bad = 0, cases = 0;
    // cuts while the journal is written
    for (uint32_t j = 1; j <= jtotal; j++)
    {
        rig_reset(&r);
        rig_power_on(&r);
        r.jcut_at = j;
        dm_tx_result res = rig_apply(&r, &cs, NULL, DM_DEV_CARD, &rep);
        rig_power_on(&r);
        uint32_t st = rig_jstate(&r);
        bool ok;
        if (dm_jstate_pending(st))
        {
            dm_tx_result u = rig_undo(&r, &rep);
            ok = (u == DM_TX_ROLLED_BACK || u == DM_TX_NOCHANGE) && rig_pristine(&r) &&
                 !dm_jstate_pending(rig_jstate(&r));
        }
        else if (st == DM_J_DONE)
            ok = rig_holds_plan(&r, &cs);
        else
            ok = res != DM_TX_OK && r.cow.writes == 0 && rig_pristine(&r);
        cases++;
        if (!ok)
        {
            bad++;
            fprintf(stderr, "  journal cut at write %u: state %u, result %s\n", (unsigned)j, (unsigned)st,
                    dm_tx_result_name(res));
        }
    }
    // cuts during the device writes, then during the undo that follows
    for (int tear = 0; tear < 2; tear++)
        for (uint32_t k = 1; k <= dtotal; k++)
            for (uint32_t u = 0; u <= k; u++)
            {
                rig_reset(&r);
                rig_power_on(&r);
                r.cow.cut_at = k;
                r.cow.tear = tear;
                dm_tx_result res = rig_apply(&r, &cs, NULL, DM_DEV_CARD, &rep);
                rig_power_on(&r);
                bool ok = res != DM_TX_OK && rig_jstate(&r) == DM_J_WRITING;
                if (u)
                {
                    // the undo at the next start is cut too
                    r.cow.cut_at = r.cow.writes + u;
                    r.cow.tear = tear;
                    dm_tx_result u1 = rig_undo(&r, &rep);
                    rig_power_on(&r);
                    ok = ok && (u1 != DM_TX_ROLLED_BACK || rig_pristine(&r)) && (u1 == DM_TX_ROLLED_BACK ||
                                                                                   dm_jstate_pending(rig_jstate(&r)));
                }
                dm_tx_result u2 = rig_undo(&r, &rep);
                ok = ok && (u2 == DM_TX_ROLLED_BACK || u2 == DM_TX_NOCHANGE) && rig_pristine(&r) &&
                     rig_jstate(&r) == DM_J_UNDONE;
                cases++;
                if (!ok)
                {
                    bad++;
                    fprintf(stderr, "  device cut at write %u (tear %d, undo cut %u): undo %s, %s\n", (unsigned)k,
                            tear, (unsigned)u, dm_tx_result_name(u2), rep.error);
                }
            }
    CHECK(cases > 30);
    CHECK_EQ(bad, 0);
    dm_cs_free(&cs);
    rig_close(&r);
}

// ---------------------------------------------------------------------------
// FAT repairs

const tt_case repair_tests[] = {
    TT_CASE(test_cs_fat_entries), TT_CASE(test_tx_apply_undo), TT_CASE(test_tx_refusals),
    TT_CASE(test_tx_write_errors), TT_CASE(test_tx_power_cuts), { NULL, NULL },
};
