// DS Medic - unit tests of the repairs: the image with faults to order. rig.h says what it does.
// SPDX-License-Identifier: MIT
#include <stdlib.h>

#include "rig.h"

static int cow_find(const cow_dev *c, uint32_t lba)
{
    for (uint32_t i = 0; i < c->n; i++)
        if (c->lba[i] == lba)
            return (int)i;
    return -1;
}

bool cow_read(void *ctx, uint32_t sector, uint32_t count, void *buf)
{
    cow_dev *c = (cow_dev *)ctx;
    if (c->dead || !dm_bd_read(&c->base, sector, count, buf))
        return false;
    for (uint32_t i = 0; i < c->n; i++)
        if (c->lba[i] >= sector && c->lba[i] < sector + count)
            memcpy((uint8_t *)buf + (size_t)(c->lba[i] - sector) * 512, c->data + (size_t)i * 512, 512);
    return true;
}

void cow_store(cow_dev *c, uint32_t lba, const uint8_t *d)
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

bool rig_open(rig *r, const char *name, bool ram)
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

void rig_close(rig *r)
{
    tt_img_close(&r->img);
    free(r->cow.lba);
    free(r->cow.data);
    free(r->jmem);
    memset(r, 0, sizeof(*r));
}

void rig_reset(rig *r)
{
    cow_dev *c = &r->cow;
    c->n = 0;
    c->writes = 0;
    memset(r->jmem, 0, DM_J_BYTES);
    r->jwrites = 0;
}

void rig_power_on(rig *r)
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

bool rig_pristine(rig *r)
{
    uint8_t b[512];
    for (uint32_t i = 0; i < r->cow.n; i++)
        if (!dm_bd_read(&r->cow.base, r->cow.lba[i], 1, b) || memcmp(b, r->cow.data + (size_t)i * 512, 512) != 0)
            return false;
    return true;
}

uint32_t rig_jstate(rig *r)
{
    bool dead = r->cow.dead;
    r->cow.dead = false;
    dm_jinfo ji;
    bool ok = dm_journal_info(&r->js, &ji) && ji.valid;
    r->cow.dead = dead;
    return ok ? ji.state : DM_J_CLEAN;
}

void rig_poke(rig *r, uint32_t lba, uint32_t off, const void *p, uint32_t len)
{
    uint8_t b[512];
    CHECK(cow_read(&r->cow, lba, 1, b));
    memcpy(b + off, p, len);
    cow_store(&r->cow, lba, b);
}

void rig_commit_raw(rig *r, dm_changeset *cs)
{
    for (uint32_t i = 0; i < cs->n; i++)
        cow_store(&r->cow, cs->e[i].sector, cs->e[i].data);
}

dm_tx_result rig_apply(rig *r, const dm_changeset *cs, const dm_fat *v, uint32_t device, dm_tx_report *rep)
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

dm_tx_result rig_undo(rig *r, dm_tx_report *rep)
{
    return dm_tx_undo(&r->bd, &r->js, 0xC0FFEEu, NULL, NULL, rep);
}

dm_fat *rig_mount(rig *r, uint32_t lba, uint32_t sectors)
{
    dm_fat *v = (dm_fat *)calloc(1, sizeof(dm_fat));
    int rc = sectors ? dm_fat_mount(v, &r->bd, lba, sectors) : dm_fat_mount_auto(v, &r->bd, NULL);
    CHECK_EQ(rc, DM_FAT_OK);
    return v;
}

dm_fat *rig_remount(rig *r, dm_fat *v)
{
    uint32_t lba = v->part_lba, n = v->part_sectors;
    free(v);
    return rig_mount(r, lba, n);
}

void rig_plan(rig *r, dm_changeset *cs, const uint32_t *secs, int n)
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

bool rig_holds_plan(rig *r, const dm_changeset *cs)
{
    uint8_t b[512];
    for (uint32_t i = 0; i < cs->n; i++)
        if (!dm_bd_read(&r->bd, cs->e[i].sector, 1, b) || memcmp(b, cs->e[i].data, 512) != 0)
            return false;
    return true;
}
