// DS Medic - unit tests: the repair engine (change sets, undo journal,
// verified writes, rollback, power cuts at every point) and the FAT repairs
// of Repair Mode, run on copy-on-write views of the test images.
// SPDX-License-Identifier: MIT
#include <stdlib.h>

#include "clock.h"
#include "dm_fat.h"
#include "fatfix.h"
#include "repair.h"
#include "tt.h"

// ---------------------------------------------------------------------------
// copy-on-write device with fault injection

#define MAXF 8

typedef struct
{
    dm_blockdev base;
    uint32_t *lba;
    uint8_t *data;
    uint32_t n, cap;
    uint32_t writes; // sector writes so far (attempts included)
    // faults
    uint32_t fail_lba[MAXF]; // writes to these sectors fail...
    int nfail;
    uint32_t fail_from;    // ...from this write number on (0 = always)
    uint32_t corrupt_lba;  // the next corrupt_left writes to this sector store damaged data
    uint32_t corrupt_left;
    uint32_t cut_at; // the power fails during this write number...
    bool tear;       // ...which then lands only half
    bool dead;       // no power: every access fails
} cow_dev;

static int cow_find(const cow_dev *c, uint32_t lba)
{
    for (uint32_t i = 0; i < c->n; i++)
        if (c->lba[i] == lba)
            return (int)i;
    return -1;
}

static bool cow_read(void *ctx, uint32_t sector, uint32_t count, void *buf)
{
    cow_dev *c = (cow_dev *)ctx;
    if (c->dead || !dm_bd_read(&c->base, sector, count, buf))
        return false;
    for (uint32_t i = 0; i < c->n; i++)
        if (c->lba[i] >= sector && c->lba[i] < sector + count)
            memcpy((uint8_t *)buf + (size_t)(c->lba[i] - sector) * 512, c->data + (size_t)i * 512, 512);
    return true;
}

static void cow_store(cow_dev *c, uint32_t lba, const uint8_t *d)
{
    int i = cow_find(c, lba);
    if (i < 0)
    {
        if (c->n == c->cap)
        {
            c->cap = c->cap ? c->cap * 2 : 64;
            c->lba = (uint32_t *)realloc(c->lba, c->cap * sizeof(uint32_t));
            c->data = (uint8_t *)realloc(c->data, (size_t)c->cap * 512);
        }
        i = (int)c->n++;
        c->lba[i] = lba;
    }
    memcpy(c->data + (size_t)i * 512, d, 512);
}

static bool cow_write(void *ctx, uint32_t sector, uint32_t count, const void *buf)
{
    cow_dev *c = (cow_dev *)ctx;
    const uint8_t *src = (const uint8_t *)buf;
    for (uint32_t k = 0; k < count; k++, src += 512)
    {
        uint32_t lba = sector + k;
        if (c->dead)
            return false;
        uint32_t w = ++c->writes;
        for (int i = 0; i < c->nfail; i++)
            if (c->fail_lba[i] == lba && w >= c->fail_from)
                return false;
        uint8_t d[512];
        memcpy(d, src, 512);
        if (lba == c->corrupt_lba && c->corrupt_left)
        {
            c->corrupt_left--;
            d[100] ^= 0x5A;
        }
        if (c->cut_at && w == c->cut_at)
        {
            if (c->tear)
            {
                uint8_t old[512];
                cow_read(c, lba, 1, old);
                memcpy(old, d, 256);
                memcpy(d, old, 512);
            }
            cow_store(c, lba, d);
            c->dead = true;
            return false;
        }
        cow_store(c, lba, d);
    }
    return true;
}

// An image, its copy-on-write view and an undo journal in memory. The
// journal shares the power with the device.
typedef struct
{
    tt_img img;
    cow_dev cow;
    dm_blockdev bd;
    uint8_t *jmem;
    uint32_t jwrites, jcut_at;
    dm_jstore js;
} rig;

static bool js_read(void *ctx, uint32_t off, void *buf, uint32_t len)
{
    rig *r = (rig *)ctx;
    if (r->cow.dead || off + len > DM_J_BYTES)
        return false;
    memcpy(buf, r->jmem + off, len);
    return true;
}

static bool js_write(void *ctx, uint32_t off, const void *buf, uint32_t len)
{
    rig *r = (rig *)ctx;
    if (r->cow.dead || off + len > DM_J_BYTES)
        return false;
    uint32_t w = ++r->jwrites;
    memcpy(r->jmem + off, buf, len);
    if (r->jcut_at && w == r->jcut_at)
        r->cow.dead = true;
    return true;
}

static bool rig_open(rig *r, const char *name, bool ram)
{
    memset(r, 0, sizeof(*r));
    if (!tt_img_open(&r->img, tt_path(name), ram))
        return false;
    tt_img_bd(&r->img, &r->cow.base);
    r->bd.read = cow_read;
    r->bd.write = cow_write;
    r->bd.ctx = &r->cow;
    r->bd.num_sectors = r->cow.base.num_sectors;
    r->jmem = (uint8_t *)calloc(1, DM_J_BYTES);
    r->js.read = js_read;
    r->js.write = js_write;
    r->js.ctx = r;
    return r->jmem != NULL;
}

static void rig_close(rig *r)
{
    tt_img_close(&r->img);
    free(r->cow.lba);
    free(r->cow.data);
    free(r->jmem);
    memset(r, 0, sizeof(*r));
}

// Throws away every change and the journal: the image as it was.
static void rig_reset(rig *r)
{
    cow_dev *c = &r->cow;
    c->n = 0;
    c->writes = 0;
    memset(r->jmem, 0, DM_J_BYTES);
    r->jwrites = 0;
}

static void rig_power_on(rig *r)
{
    cow_dev *c = &r->cow;
    c->nfail = 0;
    c->fail_from = 0;
    c->corrupt_left = 0;
    c->cut_at = 0;
    c->tear = false;
    c->dead = false;
    r->jcut_at = 0;
}

// The device holds exactly the original image.
static bool rig_pristine(rig *r)
{
    uint8_t b[512];
    for (uint32_t i = 0; i < r->cow.n; i++)
        if (!dm_bd_read(&r->cow.base, r->cow.lba[i], 1, b) || memcmp(b, r->cow.data + (size_t)i * 512, 512) != 0)
            return false;
    return true;
}

static uint32_t rig_jstate(rig *r)
{
    bool dead = r->cow.dead;
    r->cow.dead = false;
    dm_jinfo ji;
    bool ok = dm_journal_info(&r->js, &ji) && ji.valid;
    r->cow.dead = dead;
    return ok ? ji.state : DM_J_CLEAN;
}

static void poke(rig *r, uint32_t lba, uint32_t off, const void *p, uint32_t len)
{
    uint8_t b[512];
    CHECK(cow_read(&r->cow, lba, 1, b));
    memcpy(b + off, p, len);
    cow_store(&r->cow, lba, b);
}

// Writes a change set straight to the device (another device changed it).
static void commit_raw(rig *r, dm_changeset *cs)
{
    for (uint32_t i = 0; i < cs->n; i++)
        cow_store(&r->cow, cs->e[i].sector, cs->e[i].data);
}

static dm_tx_result apply(rig *r, const dm_changeset *cs, const dm_fat *v, uint32_t device, dm_tx_report *rep)
{
    dm_tx_opts o;
    memset(&o, 0, sizeof(o));
    o.js = &r->js;
    o.device = device;
    o.fingerprint = 0xC0FFEEu;
    o.time = 1798000000u;
    o.title = "unit test";
    o.min_sector = v ? v->part_lba + 1 : 1;
    o.max_sector = v ? v->part_lba + v->part_sectors : r->bd.num_sectors;
    return dm_tx_apply(cs, &o, rep);
}

static dm_tx_result undo(rig *r, dm_tx_report *rep)
{
    return dm_tx_undo(&r->bd, &r->js, 0xC0FFEEu, NULL, NULL, rep);
}

static dm_fat *mount_vol(rig *r, uint32_t lba, uint32_t sectors)
{
    dm_fat *v = (dm_fat *)calloc(1, sizeof(dm_fat));
    int rc = sectors ? dm_fat_mount(v, &r->bd, lba, sectors) : dm_fat_mount_auto(v, &r->bd, NULL);
    CHECK_EQ(rc, DM_FAT_OK);
    return v;
}

static dm_fat *remount(rig *r, dm_fat *v)
{
    uint32_t lba = v->part_lba, n = v->part_sectors;
    free(v);
    return mount_vol(r, lba, n);
}

// Plans a change of each sector in secs[] (some bytes flipped).
static void plan_sectors(rig *r, dm_changeset *cs, const uint32_t *secs, int n)
{
    dm_cs_init(cs, &r->bd);
    for (int i = 0; i < n; i++)
    {
        uint8_t *d = dm_cs_sector(cs, secs[i]);
        CHECK(d != NULL);
        if (d)
            for (int k = 0; k < 512; k += 7)
                d[k] ^= (uint8_t)(0xA5 + i);
    }
}

static bool holds_plan(rig *r, const dm_changeset *cs)
{
    uint8_t b[512];
    for (uint32_t i = 0; i < cs->n; i++)
        if (!dm_bd_read(&r->bd, cs->e[i].sector, 1, b) || memcmp(b, cs->e[i].data, 512) != 0)
            return false;
    return true;
}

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
        dm_fat *v = mount_vol(&r, 0, 0);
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
        CHECK_EQ(apply(&r, &cs, v, DM_DEV_CARD, &rep), DM_TX_OK);
        v = remount(&r, v);
        CHECK_EQ(dm_fat_next(v, a, 0), DM_FAT_EOC);
        CHECK_EQ(dm_fat_next(v, a, 1), 0x123);
        CHECK_EQ(dm_fat_next(v, a - 1, 0), prev);
        CHECK_EQ(undo(&r, &rep), DM_TX_ROLLED_BACK);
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
    plan_sectors(&r, &cs, k_secs, 3);
    dm_tx_report rep;
    CHECK_EQ(apply(&r, &cs, NULL, DM_DEV_CARD, &rep), DM_TX_OK);
    CHECK_EQ(rep.planned, 3);
    CHECK_EQ(rep.written, 3);
    CHECK(holds_plan(&r, &cs));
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
    CHECK_EQ(apply(&r, &cs, NULL, DM_DEV_CARD, &rep), DM_TX_NOCHANGE);
    CHECK_EQ(r.cow.writes, w);

    // the journal of another device is refused
    CHECK_EQ(dm_tx_undo(&r.bd, &r.js, 0x1234u, NULL, NULL, &rep), DM_TX_ABORTED);
    CHECK(strstr(rep.error, "different") != NULL);
    CHECK_EQ(r.cow.writes, w);
    CHECK(holds_plan(&r, &cs));

    // undo puts back every original, byte for byte
    CHECK_EQ(undo(&r, &rep), DM_TX_ROLLED_BACK);
    CHECK_EQ(rep.restored, 3);
    CHECK(rig_pristine(&r));
    CHECK_EQ(rig_jstate(&r), DM_J_UNDONE);
    CHECK_EQ(undo(&r, &rep), DM_TX_NOCHANGE);
    CHECK(rig_pristine(&r));

    // a second transaction gets the next sequence number
    CHECK_EQ(apply(&r, &cs, NULL, DM_DEV_CARD, &rep), DM_TX_OK);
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
    plan_sectors(&r, &cs, s0, 1);
    CHECK_EQ(apply(&r, &cs, NULL, DM_DEV_CARD, &rep), DM_TX_ABORTED);
    CHECK(strstr(rep.error, "outside") != NULL);
    CHECK_EQ(rep.bad_sector, 0);
    CHECK_EQ(r.cow.writes, 0);
    CHECK_EQ(r.jwrites, 0);
    dm_cs_free(&cs);

    // a plan that changes nothing
    dm_cs_init(&cs, &r.bd);
    CHECK(dm_cs_sector(&cs, 4000) != NULL);
    CHECK_EQ(apply(&r, &cs, NULL, DM_DEV_CARD, &rep), DM_TX_NOCHANGE);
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
    CHECK_EQ(apply(&r, &cs, NULL, DM_DEV_CARD, &rep), DM_TX_ABORTED);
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
    plan_sectors(&r, &cs, k_secs, 4);
    r.cow.cut_at = 2;
    CHECK(apply(&r, &cs, NULL, DM_DEV_CARD, &rep) != DM_TX_OK);
    rig_power_on(&r);
    CHECK_EQ(rig_jstate(&r), DM_J_WRITING);
    uint32_t w = r.cow.writes;
    CHECK_EQ(apply(&r, &cs, NULL, DM_DEV_CARD, &rep), DM_TX_ABORTED);
    CHECK(strstr(rep.error, "undone first") != NULL);
    CHECK_EQ(r.cow.writes, w);

    // damaged undo data: the undo refuses and writes nothing
    uint8_t keep;
    uint32_t slot0 = (1u + DM_J_TABLE_SECTORS) * 512u;
    keep = r.jmem[slot0 + 9];
    r.jmem[slot0 + 9] ^= 0xFF;
    CHECK_EQ(undo(&r, &rep), DM_TX_ABORTED);
    CHECK(strstr(rep.error, "damaged") != NULL);
    CHECK_EQ(r.cow.writes, w);
    r.jmem[slot0 + 9] = keep;

    // something else changed the device after the interruption: left alone
    uint8_t junk[16] = "changed by a PC";
    poke(&r, k_secs[3], 0, junk, sizeof(junk));
    CHECK_EQ(undo(&r, &rep), DM_TX_ABORTED);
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
    plan_sectors(&r, &cs, k_secs, 4);

    // a sector that refuses every write: the earlier ones are put back
    r.cow.fail_lba[0] = k_secs[2];
    r.cow.nfail = 1;
    CHECK_EQ(apply(&r, &cs, NULL, DM_DEV_CARD, &rep), DM_TX_ROLLED_BACK);
    CHECK_EQ(rep.written, 2);
    CHECK_EQ(rep.bad_sector, k_secs[2]);
    CHECK(rig_pristine(&r));
    CHECK_EQ(rig_jstate(&r), DM_J_UNDONE);
    rig_power_on(&r);

    // a write that lands damaged (twice: the retry too) is caught by the read-back
    rig_reset(&r);
    r.cow.corrupt_lba = k_secs[3];
    r.cow.corrupt_left = 2;
    CHECK_EQ(apply(&r, &cs, NULL, DM_DEV_CARD, &rep), DM_TX_ROLLED_BACK);
    CHECK_EQ(rep.bad_sector, k_secs[3]);
    CHECK(rig_pristine(&r));
    rig_power_on(&r);

    // one damaged write is retried and the repair still succeeds
    rig_reset(&r);
    r.cow.corrupt_lba = k_secs[1];
    r.cow.corrupt_left = 1;
    CHECK_EQ(apply(&r, &cs, NULL, DM_DEV_CARD, &rep), DM_TX_OK);
    CHECK(holds_plan(&r, &cs));
    rig_power_on(&r);

    // the rollback itself fails half-way: DAMAGED, with the sectors in a mix
    // (new, original, new, original) that no interrupted write leaves behind
    rig_reset(&r);
    r.cow.fail_lba[0] = k_secs[0];
    r.cow.fail_lba[1] = k_secs[2];
    r.cow.fail_lba[2] = k_secs[3];
    r.cow.nfail = 3;
    r.cow.fail_from = 4;
    CHECK_EQ(apply(&r, &cs, NULL, DM_DEV_CARD, &rep), DM_TX_DAMAGED);
    CHECK_EQ(rig_jstate(&r), DM_J_DAMAGED);
    CHECK(dm_jstate_pending(DM_J_DAMAGED));
    rig_power_on(&r);
    // a WRITING journal would refuse such a mix...
    CHECK(dm_journal_set_state(&r.js, DM_J_WRITING));
    uint32_t w = r.cow.writes;
    CHECK_EQ(undo(&r, &rep), DM_TX_ABORTED);
    CHECK_EQ(r.cow.writes, w);
    // ...but after a failed rollback it is expected, and the retry puts everything back
    CHECK(dm_journal_set_state(&r.js, DM_J_DAMAGED));
    CHECK_EQ(undo(&r, &rep), DM_TX_ROLLED_BACK);
    CHECK_EQ(rep.restored, 2);
    CHECK(rig_pristine(&r));
    CHECK_EQ(rig_jstate(&r), DM_J_UNDONE);

    // an undo that fails again keeps the journal DAMAGED for the next start
    rig_reset(&r);
    r.cow.fail_lba[0] = k_secs[1];
    r.cow.fail_lba[1] = k_secs[3];
    r.cow.nfail = 2;
    r.cow.fail_from = 3;
    CHECK_EQ(apply(&r, &cs, NULL, DM_DEV_CARD, &rep), DM_TX_DAMAGED);
    CHECK_EQ(undo(&r, &rep), DM_TX_DAMAGED);
    CHECK_EQ(rig_jstate(&r), DM_J_DAMAGED);
    rig_power_on(&r);
    CHECK_EQ(undo(&r, &rep), DM_TX_ROLLED_BACK);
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
    plan_sectors(&r, &cs, k_secs, 4);
    CHECK_EQ(apply(&r, &cs, NULL, DM_DEV_CARD, &rep), DM_TX_OK);
    uint32_t jtotal = r.jwrites, dtotal = r.cow.writes;
    CHECK_EQ(dtotal, 4);

    int bad = 0, cases = 0;
    // cuts while the journal is written
    for (uint32_t j = 1; j <= jtotal; j++)
    {
        rig_reset(&r);
        rig_power_on(&r);
        r.jcut_at = j;
        dm_tx_result res = apply(&r, &cs, NULL, DM_DEV_CARD, &rep);
        rig_power_on(&r);
        uint32_t st = rig_jstate(&r);
        bool ok;
        if (dm_jstate_pending(st))
        {
            dm_tx_result u = undo(&r, &rep);
            ok = (u == DM_TX_ROLLED_BACK || u == DM_TX_NOCHANGE) && rig_pristine(&r) &&
                 !dm_jstate_pending(rig_jstate(&r));
        }
        else if (st == DM_J_DONE)
            ok = holds_plan(&r, &cs);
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
                dm_tx_result res = apply(&r, &cs, NULL, DM_DEV_CARD, &rep);
                rig_power_on(&r);
                bool ok = res != DM_TX_OK && rig_jstate(&r) == DM_J_WRITING;
                if (u)
                {
                    // the undo at the next start is cut too
                    r.cow.cut_at = r.cow.writes + u;
                    r.cow.tear = tear;
                    dm_tx_result u1 = undo(&r, &rep);
                    rig_power_on(&r);
                    ok = ok && (u1 != DM_TX_ROLLED_BACK || rig_pristine(&r)) && (u1 == DM_TX_ROLLED_BACK ||
                                                                                   dm_jstate_pending(rig_jstate(&r)));
                }
                dm_tx_result u2 = undo(&r, &rep);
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

// The first cluster of a chain of at least two clusters (a file's start).
static uint32_t find_chain(dm_fat *v)
{
    for (uint32_t c = 2; c <= v->num_clusters + 1; c++)
    {
        uint32_t n = dm_fat_next(v, c, 0);
        if (n >= 2 && n <= v->num_clusters + 1)
            return c;
    }
    return 0;
}

static int find_free(dm_fat *v, uint32_t *out, int want)
{
    int n = 0;
    for (uint32_t c = v->num_clusters + 1; c >= 2 && n < want; c--)
        if (dm_fat_next(v, c, 0) == 0 && dm_fat_next(v, c, 1) == 0)
            out[n++] = c;
    return n;
}

static void test_fix_fat_sync(void)
{
    rig r;
    if (!rig_open(&r, "fat16.img", true))
    {
        CHECK(0);
        return;
    }
    char why[128];
    dm_fat *v = mount_vol(&r, 0, 0);
    dm_changeset cs;
    dm_cs_init(&cs, &r.bd);
    int src = -1;
    uint32_t nsec = 0, err = 0;
    CHECK(!dm_fix_plan_fat_sync(v, &cs, &src, &nsec, &err, NULL, NULL, why, sizeof(why)));
    CHECK(strstr(why, "already identical") != NULL);
    dm_cs_free(&cs);

    // copy 2 is stale (it shows a lost chain): copy 1 is kept
    uint32_t fr[2];
    CHECK_EQ(find_free(v, fr, 2), 2);
    dm_cs_init(&cs, &r.bd);
    CHECK(dm_cs_fat_set(&cs, v, 1, fr[0], fr[1]));
    CHECK(dm_cs_fat_set(&cs, v, 1, fr[1], DM_FAT_EOC));
    commit_raw(&r, &cs);
    dm_cs_free(&cs);
    v = remount(&r, v);
    CHECK(dm_fat_compare_copies(v, 1, NULL, NULL) > 0);
    dm_cs_init(&cs, &r.bd);
    CHECK(dm_fix_plan_fat_sync(v, &cs, &src, &nsec, &err, NULL, NULL, why, sizeof(why)));
    CHECK_EQ(src, 0);
    CHECK(nsec >= 1);
    CHECK_EQ(err, 0);
    dm_tx_report rep;
    CHECK_EQ(apply(&r, &cs, v, DM_DEV_CARD, &rep), DM_TX_OK);
    dm_cs_free(&cs);
    v = remount(&r, v);
    CHECK_EQ(dm_fat_compare_copies(v, 1, NULL, NULL), 0);
    CHECK(dm_fix_check_fat_sync(v, err, why, sizeof(why)));
    CHECK_EQ(dm_fat_next(v, fr[0], 1), 0);

    // copy 1 is damaged (a file's chain is cut): copy 2 is kept
    uint32_t c = find_chain(v);
    CHECK(c != 0);
    uint32_t nx = dm_fat_next(v, c, 0);
    dm_cs_init(&cs, &r.bd);
    CHECK(dm_cs_fat_set(&cs, v, 0, c, 0));
    commit_raw(&r, &cs);
    dm_cs_free(&cs);
    v = remount(&r, v);
    dm_cs_init(&cs, &r.bd);
    CHECK(dm_fix_plan_fat_sync(v, &cs, &src, &nsec, &err, NULL, NULL, why, sizeof(why)));
    CHECK_EQ(src, 1);
    CHECK_EQ(nsec, 1);
    CHECK_EQ(apply(&r, &cs, v, DM_DEV_CARD, &rep), DM_TX_OK);
    dm_cs_free(&cs);
    v = remount(&r, v);
    CHECK_EQ(dm_fat_next(v, c, 0), nx);
    CHECK(dm_fix_check_fat_sync(v, err, why, sizeof(why)));
    dm_chk_result chk;
    CHECK(dm_fat_check(v, NULL, &chk));
    CHECK_EQ(dm_chk_errors(&chk), 0);
    free(v);
    rig_close(&r);
}

// Makes a structural error: the end of a file's chain points at a free cluster.
static bool break_chain(rig *r, dm_fat *v)
{
    uint32_t fr[1];
    if (find_free(v, fr, 1) != 1)
        return false;
    uint32_t end = 0;
    for (uint32_t c = 2; c <= v->num_clusters + 1 && !end; c++)
        if (dm_fat_is_eoc(dm_fat_next(v, c, 0)) && c != v->root_cluster)
            end = c;
    if (!end && v->type == DM_FS_FAT32 && dm_fat_is_eoc(dm_fat_next(v, v->root_cluster, 0)))
        end = v->root_cluster; // an empty card: the root folder's chain
    for (uint32_t c = end; c; c = 0)
        {
            dm_changeset cs;
            dm_cs_init(&cs, &r->bd);
            bool ok = dm_cs_fat_set(&cs, v, -1, c, fr[0]);
            commit_raw(r, &cs);
            dm_cs_free(&cs);
            return ok;
        }
    return false;
}

static void set_flags(rig *r, dm_fat *v, bool clean)
{
    for (int k = 0; k < v->num_fats; k++)
    {
        uint32_t lba = v->fat_lba + (uint32_t)k * v->fat_size;
        uint8_t b[512];
        CHECK(cow_read(&r->cow, lba, 1, b));
        if (v->type == DM_FS_FAT32)
            b[7] = (uint8_t)(clean ? b[7] | 0x08 : b[7] & ~0x08);
        else
            b[3] = (uint8_t)(clean ? b[3] | 0x80 : b[3] & ~0x80);
        cow_store(&r->cow, lba, b);
    }
}

static void test_fix_dirty(void)
{
    static const char *const imgs[] = { "fat16.img", "fat32_small.img" };
    for (unsigned t = 0; t < DM_ARRAY_LEN(imgs); t++)
    {
        rig r;
        if (!rig_open(&r, imgs[t], true))
        {
            CHECK(0);
            continue;
        }
        char why[128];
        dm_fat *v = mount_vol(&r, 0, 0);
        bool clean = false, noerr = false;
        CHECK(dm_fat_dirty_flags(v, &clean, &noerr));
        CHECK(clean);
        dm_changeset cs;
        dm_cs_init(&cs, &r.bd);
        CHECK(!dm_fix_plan_dirty(v, &cs, NULL, NULL, why, sizeof(why)));
        CHECK(strstr(why, "cleanly") != NULL);
        dm_cs_free(&cs);

        set_flags(&r, v, false);
        v = remount(&r, v);
        bool noerr0 = false;
        CHECK(dm_fat_dirty_flags(v, &clean, &noerr0));
        CHECK(!clean);
        dm_cs_init(&cs, &r.bd);
        CHECK(dm_fix_plan_dirty(v, &cs, NULL, NULL, why, sizeof(why)));
        dm_tx_report rep;
        CHECK_EQ(apply(&r, &cs, v, DM_DEV_CARD, &rep), DM_TX_OK);
        CHECK_EQ(rep.written, v->num_fats);
        dm_cs_free(&cs);
        v = remount(&r, v);
        CHECK(dm_fat_dirty_flags(v, &clean, &noerr));
        CHECK(clean);
        CHECK_EQ(noerr, noerr0);
        CHECK(dm_fix_check_dirty(v, why, sizeof(why)));
        CHECK_EQ(dm_fat_compare_copies(v, 1, NULL, NULL), 0);

        // refused while the file system has structural errors
        set_flags(&r, v, false);
        CHECK(break_chain(&r, v));
        v = remount(&r, v);
        dm_cs_init(&cs, &r.bd);
        CHECK(!dm_fix_plan_dirty(v, &cs, NULL, NULL, why, sizeof(why)));
        CHECK(why[0] != 0);
        dm_cs_free(&cs);
        free(v);
        rig_close(&r);
    }
}

static void test_fix_fsinfo_backup(void)
{
    rig r;
    if (!rig_open(&r, "fat32_small.img", true))
    {
        CHECK(0);
        return;
    }
    char why[128];
    dm_tx_report rep;
    dm_changeset cs;
    dm_fat *v = mount_vol(&r, 0, 0);
    CHECK_EQ(v->type, DM_FS_FAT32);
    dm_fsinfo fi;
    CHECK(dm_fat_fsinfo(v, &fi) && fi.present && fi.sig_ok);
    dm_cs_init(&cs, &r.bd);
    CHECK(!dm_fix_plan_fsinfo(v, &cs, why, sizeof(why)));
    CHECK(strstr(why, "fine") != NULL);
    CHECK(!dm_fix_plan_backup_boot(v, &cs, why, sizeof(why)));
    CHECK(strstr(why, "already matches") != NULL);
    dm_cs_free(&cs);

    // FSInfo with a damaged signature: rebuilt with the counted free space
    poke(&r, v->part_lba + v->fsinfo_sector, 0, "XXXX", 4);
    v = remount(&r, v);
    CHECK(dm_fat_fsinfo(v, &fi) && !fi.sig_ok);
    dm_cs_init(&cs, &r.bd);
    CHECK(dm_fix_plan_fsinfo(v, &cs, why, sizeof(why)));
    CHECK_EQ(apply(&r, &cs, v, DM_DEV_CARD, &rep), DM_TX_OK);
    CHECK_EQ(rep.written, 1);
    dm_cs_free(&cs);
    v = remount(&r, v);
    dm_fat_usage u;
    CHECK(dm_fat_count(v, &u, NULL, NULL));
    CHECK(dm_fat_fsinfo(v, &fi) && fi.sig_ok);
    CHECK_EQ(fi.free_count, u.free_clusters);
    CHECK(dm_fix_check_fsinfo(v, why, sizeof(why)));

    // backup boot sector that differs: the primary is copied over it
    uint8_t prim[512], back[512];
    CHECK(dm_bd_read(&r.bd, v->part_lba, 1, prim));
    poke(&r, v->part_lba + v->backup_boot, 3, "BROKEN!!", 8);
    v = remount(&r, v);
    CHECK_EQ(dm_fat_backup_boot_ok(v), 0);
    dm_cs_init(&cs, &r.bd);
    CHECK(dm_fix_plan_backup_boot(v, &cs, why, sizeof(why)));
    CHECK_EQ(apply(&r, &cs, v, DM_DEV_CARD, &rep), DM_TX_OK);
    dm_cs_free(&cs);
    v = remount(&r, v);
    CHECK_EQ(dm_fat_backup_boot_ok(v), 1);
    CHECK(dm_fix_check_backup_boot(v, why, sizeof(why)));
    CHECK(dm_bd_read(&r.bd, v->part_lba, 1, back) && memcmp(prim, back, 512) == 0);
    free(v);
    rig_close(&r);
}

static void test_fix_lost(void)
{
    static const char *const imgs[] = { "fat16.img", "fat32_small.img", "fat12.img" };
    for (unsigned t = 0; t < DM_ARRAY_LEN(imgs); t++)
    {
        rig r;
        if (!rig_open(&r, imgs[t], true))
        {
            CHECK(0);
            continue;
        }
        char why[128];
        dm_tx_report rep;
        dm_changeset cs;
        dm_fat *v = mount_vol(&r, 0, 0);
        dm_fat_usage u0;
        CHECK(dm_fat_count(v, &u0, NULL, NULL));
        dm_cs_init(&cs, &r.bd);
        CHECK(!dm_fix_plan_lost(v, &cs, NULL, NULL, NULL, why, sizeof(why)));
        CHECK(strstr(why, "No lost") != NULL);
        dm_cs_free(&cs);

        // three clusters allocated as a chain that no file uses
        uint32_t fr[3];
        CHECK_EQ(find_free(v, fr, 3), 3);
        dm_cs_init(&cs, &r.bd);
        CHECK(dm_cs_fat_set(&cs, v, -1, fr[0], fr[1]));
        CHECK(dm_cs_fat_set(&cs, v, -1, fr[1], fr[2]));
        CHECK(dm_cs_fat_set(&cs, v, -1, fr[2], DM_FAT_EOC));
        commit_raw(&r, &cs);
        dm_cs_free(&cs);
        v = remount(&r, v);
        dm_chk_result chk;
        CHECK(dm_fat_check(v, NULL, &chk));
        CHECK_EQ(chk.lost_clusters, 3);
        CHECK_EQ(chk.lost_chains, 1);
        CHECK(!dm_fix_check_lost(v, why, sizeof(why)));

        uint32_t freed = 0;
        dm_cs_init(&cs, &r.bd);
        CHECK(dm_fix_plan_lost(v, &cs, &freed, NULL, NULL, why, sizeof(why)));
        CHECK_EQ(freed, 3);
        CHECK_EQ(apply(&r, &cs, v, DM_DEV_CARD, &rep), DM_TX_OK);
        dm_cs_free(&cs);
        v = remount(&r, v);
        CHECK(dm_fix_check_lost(v, why, sizeof(why)));
        for (int i = 0; i < 3; i++)
            CHECK_EQ(dm_fat_next(v, fr[i], 0) + dm_fat_next(v, fr[i], 1), 0);
        dm_fat_usage u1;
        CHECK(dm_fat_count(v, &u1, NULL, NULL));
        CHECK_EQ(u1.free_clusters, u0.free_clusters);
        dm_fsinfo fi;
        if (v->type == DM_FS_FAT32 && dm_fat_fsinfo(v, &fi) && fi.sig_ok && fi.free_count != 0xFFFFFFFFu)
            CHECK_EQ(fi.free_count, u1.free_clusters);
        CHECK_EQ(dm_fat_compare_copies(v, 1, NULL, NULL), 0);

        // refused while the FAT copies differ
        dm_cs_init(&cs, &r.bd);
        CHECK(dm_cs_fat_set(&cs, v, -1, fr[0], DM_FAT_EOC));
        CHECK(dm_cs_fat_set(&cs, v, 1, fr[1], DM_FAT_EOC));
        commit_raw(&r, &cs);
        dm_cs_free(&cs);
        v = remount(&r, v);
        dm_cs_init(&cs, &r.bd);
        CHECK(!dm_fix_plan_lost(v, &cs, &freed, NULL, NULL, why, sizeof(why)));
        CHECK(why[0] != 0);
        dm_cs_free(&cs);
        free(v);
        rig_close(&r);
    }
}

static dm_fat *mount_nand(rig *r)
{
    uint8_t s0[512];
    dm_mbr m;
    uint32_t lba = 0x877, n = 0x66F89;
    if (dm_bd_read(&r->bd, 0, 1, s0) && dm_mbr_parse(s0, &m) && m.sig_ok && m.p[0].sectors)
    {
        lba = m.p[0].lba;
        n = m.p[0].sectors;
    }
    return mount_vol(r, lba, n);
}

static uint8_t *read_file(dm_fat *v, const char *path, uint32_t *size)
{
    dm_fat_dirent e;
    *size = 0;
    if (!dm_fat_lookup(v, path, &e))
        return NULL;
    uint8_t *b = (uint8_t *)malloc(e.size + 1);
    dm_fat_file f;
    dm_fat_fopen(v, &e, &f);
    if (dm_fat_fread(&f, b, e.size) != (int32_t)e.size)
    {
        free(b);
        return NULL;
    }
    *size = e.size;
    return b;
}

static bool same_files(dm_fat *v, const char *a, const char *b)
{
    uint32_t na, nb;
    uint8_t *x = read_file(v, a, &na), *y = read_file(v, b, &nb);
    bool same = x && y && na == nb && na > 0 && memcmp(x, y, na) == 0;
    free(x);
    free(y);
    return same;
}

static const char k_cfg0[] = "/shared1/TWLCFG0.dat", k_cfg1[] = "/shared1/TWLCFG1.dat";

// Deletes a file the way a damaged file system loses one: the entry is
// marked deleted and its clusters are freed in both FAT copies.
static void delete_file(rig *r, dm_fat *v, const char *path)
{
    dm_fat_dirent e;
    CHECK(dm_fat_lookup(v, path, &e));
    uint8_t mark = 0xE5;
    poke(r, e.ent_lba, e.ent_off, &mark, 1);
    dm_changeset cs;
    dm_cs_init(&cs, &r->bd);
    for (uint32_t c = e.cluster, guard = 0; c >= 2 && c <= v->num_clusters + 1 && guard < 100000; guard++)
    {
        uint32_t n = dm_fat_next(v, c, 0);
        CHECK(dm_cs_fat_set(&cs, v, -1, c, 0));
        c = n;
    }
    commit_raw(r, &cs);
    dm_cs_free(&cs);
}

static void test_fix_twin(void)
{
    char why[128];
    dm_tx_report rep;
    dm_changeset cs;
    bool creates = true;

    // blank TWLCFG1.dat (the damaged test NAND): rebuilt in place from TWLCFG0.dat
    rig r;
    if (!rig_open(&r, "dsinand_unl.img", false))
    {
        CHECK(0);
        return;
    }
    dm_fat *v = mount_nand(&r);
    CHECK(!same_files(v, k_cfg1, k_cfg0));
    CHECK(!dm_fix_check_twin(v, k_cfg1, k_cfg0, why, sizeof(why)));
    dm_cs_init(&cs, &r.bd);
    CHECK(dm_fix_plan_twin(v, &cs, k_cfg1, k_cfg0, &creates, why, sizeof(why)));
    CHECK(!creates);
    CHECK_EQ(dm_cs_changes(&cs), 32);
    CHECK_EQ(apply(&r, &cs, v, DM_DEV_NAND, &rep), DM_TX_OK);
    dm_cs_free(&cs);
    v = remount(&r, v);
    CHECK(same_files(v, k_cfg1, k_cfg0));
    CHECK(dm_fix_check_twin(v, k_cfg1, k_cfg0, why, sizeof(why)));
    // and undone, the blank file is back
    CHECK_EQ(undo(&r, &rep), DM_TX_ROLLED_BACK);
    CHECK(rig_pristine(&r));
    // a twin with a wrong checksum is no good copy
    v = remount(&r, v);
    dm_fat_dirent te;
    CHECK(dm_fat_lookup(v, k_cfg0, &te));
    uint8_t other = 0x77;
    poke(&r, dm_fat_clus_lba(v, te.cluster), 0x90, &other, 1);
    v = remount(&r, v);
    dm_cs_init(&cs, &r.bd);
    CHECK(!dm_fix_plan_twin(v, &cs, k_cfg1, k_cfg0, &creates, why, sizeof(why)));
    CHECK(strstr(why, "checksum") != NULL);
    dm_cs_free(&cs);
    free(v);
    rig_close(&r);

    // missing TWLCFG1.dat: created again next to its twin
    if (!rig_open(&r, "dsinand.img", false))
    {
        CHECK(0);
        return;
    }
    v = mount_nand(&r);
    dm_chk_result chk;
    CHECK(dm_fat_check(v, NULL, &chk));
    uint32_t files0 = chk.files;
    dm_cs_init(&cs, &r.bd);
    CHECK(!dm_fix_plan_twin(v, &cs, k_cfg1, k_cfg0, &creates, why, sizeof(why))); // nothing wrong
    dm_cs_free(&cs);
    delete_file(&r, v, k_cfg1);
    v = remount(&r, v);
    dm_fat_dirent e;
    CHECK(!dm_fat_lookup(v, k_cfg1, &e));
    dm_cs_init(&cs, &r.bd);
    CHECK(dm_fix_plan_twin(v, &cs, k_cfg1, k_cfg0, &creates, why, sizeof(why)));
    CHECK(creates);
    CHECK_EQ(apply(&r, &cs, v, DM_DEV_NAND, &rep), DM_TX_OK);
    dm_cs_free(&cs);
    v = remount(&r, v);
    CHECK(same_files(v, k_cfg1, k_cfg0));
    CHECK(dm_fix_check_twin(v, k_cfg1, k_cfg0, why, sizeof(why)));
    CHECK(dm_fat_check(v, NULL, &chk));
    CHECK_EQ(dm_chk_errors(&chk), 0);
    CHECK_EQ(chk.lost_clusters, 0);
    CHECK_EQ(chk.files, files0);
    CHECK_EQ(dm_fat_compare_copies(v, 1, NULL, NULL), 0);

    // both copies gone: nothing to rebuild from
    delete_file(&r, v, k_cfg1);
    delete_file(&r, v, k_cfg0);
    v = remount(&r, v);
    dm_cs_init(&cs, &r.bd);
    CHECK(!dm_fix_plan_twin(v, &cs, k_cfg1, k_cfg0, &creates, why, sizeof(why)));
    CHECK(why[0] != 0);
    dm_cs_free(&cs);
    free(v);
    rig_close(&r);
}

// ---------------------------------------------------------------------------
// clock helpers used by the clock repair

static void test_clock_helpers(void)
{
    CHECK_EQ(dm_days_in_month(2000, 2), 29);
    CHECK_EQ(dm_days_in_month(2024, 2), 29);
    CHECK_EQ(dm_days_in_month(2026, 2), 28);
    CHECK_EQ(dm_days_in_month(2100, 2), 28);
    CHECK_EQ(dm_days_in_month(2026, 4), 30);
    CHECK_EQ(dm_days_in_month(2026, 12), 31);

    bool round = true;
    for (int64_t t = 946684800; t < 4102444800LL; t += 86400LL * 37 + 3601)
    {
        int y, m, d, hh, mm, ss;
        dm_civil_from_unix(t, &y, &m, &d, &hh, &mm, &ss);
        round &= dm_unix_from_civil(y, m, d, hh, mm, ss) == t;
    }
    CHECK(round);
    int y, m, d, hh, mm, ss;
    dm_civil_from_unix(1798454400, &y, &m, &d, &hh, &mm, &ss); // 2026-12-28 10:40:00 UTC
    CHECK(y == 2026 && m == 12 && d == 28 && hh == 10 && mm == 40 && ss == 0);

    uint8_t dt[7];
    CHECK(dm_rtc_encode(2026, 12, 20, 21, 5, 9, dt));
    static const uint8_t want[7] = { 0x26, 0x12, 0x20, 0x00, 0x21, 0x05, 0x09 }; // a Sunday
    CHECK(memcmp(dt, want, 7) == 0);
    dm_rtc_sample s;
    memset(&s, 0, sizeof(s));
    s.ok = true;
    s.stat1 = 0x02; // 24-hour mode
    memcpy(s.dt, dt, 7);
    dm_datetime dd;
    CHECK(dm_rtc_to_datetime(&s, &dd));
    CHECK(dd.year == 2026 && dd.mon == 12 && dd.day == 20 && dd.hour == 21 && dd.min == 5 && dd.sec == 9);
    CHECK_EQ(dd.unix_time, dm_unix_from_civil(2026, 12, 20, 21, 5, 9));
    CHECK(!dm_rtc_encode(1999, 12, 31, 0, 0, 0, dt));
    CHECK(!dm_rtc_encode(2100, 1, 1, 0, 0, 0, dt));
    CHECK(!dm_rtc_encode(2026, 2, 29, 0, 0, 0, dt));
    CHECK(!dm_rtc_encode(2026, 13, 1, 0, 0, 0, dt));
    CHECK(!dm_rtc_encode(2026, 1, 1, 24, 0, 0, dt));
    CHECK(dm_rtc_encode(2028, 2, 29, 23, 59, 59, dt));
}

const tt_case repair_tests[] = {
    TT_CASE(test_cs_fat_entries), TT_CASE(test_tx_apply_undo),   TT_CASE(test_tx_refusals),
    TT_CASE(test_tx_write_errors), TT_CASE(test_tx_power_cuts),   TT_CASE(test_fix_fat_sync),
    TT_CASE(test_fix_dirty),       TT_CASE(test_fix_fsinfo_backup), TT_CASE(test_fix_lost),
    TT_CASE(test_fix_twin),        TT_CASE(test_clock_helpers),   { NULL, NULL },
};
