// DS Medic - unit tests: the FAT repairs of Repair Mode, on copies of the test images.
// SPDX-License-Identifier: MIT
#include <stdlib.h>

#include "fatfix.h"
#include "rig.h"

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
    dm_fat *v = rig_mount(&r, 0, 0);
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
    rig_commit_raw(&r, &cs);
    dm_cs_free(&cs);
    v = rig_remount(&r, v);
    CHECK(dm_fat_compare_copies(v, 1, NULL, NULL) > 0);
    dm_cs_init(&cs, &r.bd);
    CHECK(dm_fix_plan_fat_sync(v, &cs, &src, &nsec, &err, NULL, NULL, why, sizeof(why)));
    CHECK_EQ(src, 0);
    CHECK(nsec >= 1);
    CHECK_EQ(err, 0);
    dm_tx_report rep;
    CHECK_EQ(rig_apply(&r, &cs, v, DM_DEV_CARD, &rep), DM_TX_OK);
    dm_cs_free(&cs);
    v = rig_remount(&r, v);
    CHECK_EQ(dm_fat_compare_copies(v, 1, NULL, NULL), 0);
    CHECK(dm_fix_check_fat_sync(v, err, why, sizeof(why)));
    CHECK_EQ(dm_fat_next(v, fr[0], 1), 0);

    // copy 1 is damaged (a file's chain is cut): copy 2 is kept
    uint32_t c = find_chain(v);
    CHECK(c != 0);
    uint32_t nx = dm_fat_next(v, c, 0);
    dm_cs_init(&cs, &r.bd);
    CHECK(dm_cs_fat_set(&cs, v, 0, c, 0));
    rig_commit_raw(&r, &cs);
    dm_cs_free(&cs);
    v = rig_remount(&r, v);
    dm_cs_init(&cs, &r.bd);
    CHECK(dm_fix_plan_fat_sync(v, &cs, &src, &nsec, &err, NULL, NULL, why, sizeof(why)));
    CHECK_EQ(src, 1);
    CHECK_EQ(nsec, 1);
    CHECK_EQ(rig_apply(&r, &cs, v, DM_DEV_CARD, &rep), DM_TX_OK);
    dm_cs_free(&cs);
    v = rig_remount(&r, v);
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
            rig_commit_raw(r, &cs);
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
        dm_fat *v = rig_mount(&r, 0, 0);
        bool clean = false, noerr = false;
        CHECK(dm_fat_dirty_flags(v, &clean, &noerr));
        CHECK(clean);
        dm_changeset cs;
        dm_cs_init(&cs, &r.bd);
        CHECK(!dm_fix_plan_dirty(v, &cs, NULL, NULL, why, sizeof(why)));
        CHECK(strstr(why, "cleanly") != NULL);
        dm_cs_free(&cs);

        set_flags(&r, v, false);
        v = rig_remount(&r, v);
        bool noerr0 = false;
        CHECK(dm_fat_dirty_flags(v, &clean, &noerr0));
        CHECK(!clean);
        dm_cs_init(&cs, &r.bd);
        CHECK(dm_fix_plan_dirty(v, &cs, NULL, NULL, why, sizeof(why)));
        dm_tx_report rep;
        CHECK_EQ(rig_apply(&r, &cs, v, DM_DEV_CARD, &rep), DM_TX_OK);
        CHECK_EQ(rep.written, v->num_fats);
        dm_cs_free(&cs);
        v = rig_remount(&r, v);
        CHECK(dm_fat_dirty_flags(v, &clean, &noerr));
        CHECK(clean);
        CHECK_EQ(noerr, noerr0);
        CHECK(dm_fix_check_dirty(v, why, sizeof(why)));
        CHECK_EQ(dm_fat_compare_copies(v, 1, NULL, NULL), 0);

        // refused while the file system has structural errors
        set_flags(&r, v, false);
        CHECK(break_chain(&r, v));
        v = rig_remount(&r, v);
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
    dm_fat *v = rig_mount(&r, 0, 0);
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
    rig_poke(&r, v->part_lba + v->fsinfo_sector, 0, "XXXX", 4);
    v = rig_remount(&r, v);
    CHECK(dm_fat_fsinfo(v, &fi) && !fi.sig_ok);
    dm_cs_init(&cs, &r.bd);
    CHECK(dm_fix_plan_fsinfo(v, &cs, why, sizeof(why)));
    CHECK_EQ(rig_apply(&r, &cs, v, DM_DEV_CARD, &rep), DM_TX_OK);
    CHECK_EQ(rep.written, 1);
    dm_cs_free(&cs);
    v = rig_remount(&r, v);
    dm_fat_usage u;
    CHECK(dm_fat_count(v, &u, NULL, NULL));
    CHECK(dm_fat_fsinfo(v, &fi) && fi.sig_ok);
    CHECK_EQ(fi.free_count, u.free_clusters);
    CHECK(dm_fix_check_fsinfo(v, why, sizeof(why)));

    // backup boot sector that differs: the primary is copied over it
    uint8_t prim[512], back[512];
    CHECK(dm_bd_read(&r.bd, v->part_lba, 1, prim));
    rig_poke(&r, v->part_lba + v->backup_boot, 3, "BROKEN!!", 8);
    v = rig_remount(&r, v);
    CHECK_EQ(dm_fat_backup_boot_ok(v), 0);
    dm_cs_init(&cs, &r.bd);
    CHECK(dm_fix_plan_backup_boot(v, &cs, why, sizeof(why)));
    CHECK_EQ(rig_apply(&r, &cs, v, DM_DEV_CARD, &rep), DM_TX_OK);
    dm_cs_free(&cs);
    v = rig_remount(&r, v);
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
        dm_fat *v = rig_mount(&r, 0, 0);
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
        rig_commit_raw(&r, &cs);
        dm_cs_free(&cs);
        v = rig_remount(&r, v);
        dm_chk_result chk;
        CHECK(dm_fat_check(v, NULL, &chk));
        CHECK_EQ(chk.lost_clusters, 3);
        CHECK_EQ(chk.lost_chains, 1);
        CHECK(!dm_fix_check_lost(v, why, sizeof(why)));

        uint32_t freed = 0;
        dm_cs_init(&cs, &r.bd);
        CHECK(dm_fix_plan_lost(v, &cs, &freed, NULL, NULL, why, sizeof(why)));
        CHECK_EQ(freed, 3);
        CHECK_EQ(rig_apply(&r, &cs, v, DM_DEV_CARD, &rep), DM_TX_OK);
        dm_cs_free(&cs);
        v = rig_remount(&r, v);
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
        rig_commit_raw(&r, &cs);
        dm_cs_free(&cs);
        v = rig_remount(&r, v);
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
    return rig_mount(r, lba, n);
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
    rig_poke(r, e.ent_lba, e.ent_off, &mark, 1);
    dm_changeset cs;
    dm_cs_init(&cs, &r->bd);
    for (uint32_t c = e.cluster, guard = 0; c >= 2 && c <= v->num_clusters + 1 && guard < 100000; guard++)
    {
        uint32_t n = dm_fat_next(v, c, 0);
        CHECK(dm_cs_fat_set(&cs, v, -1, c, 0));
        c = n;
    }
    rig_commit_raw(r, &cs);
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
    CHECK_EQ(rig_apply(&r, &cs, v, DM_DEV_NAND, &rep), DM_TX_OK);
    dm_cs_free(&cs);
    v = rig_remount(&r, v);
    CHECK(same_files(v, k_cfg1, k_cfg0));
    CHECK(dm_fix_check_twin(v, k_cfg1, k_cfg0, why, sizeof(why)));
    // and undone, the blank file is back
    CHECK_EQ(rig_undo(&r, &rep), DM_TX_ROLLED_BACK);
    CHECK(rig_pristine(&r));
    // a twin with a wrong checksum is no good copy
    v = rig_remount(&r, v);
    dm_fat_dirent te;
    CHECK(dm_fat_lookup(v, k_cfg0, &te));
    uint8_t other = 0x77;
    rig_poke(&r, dm_fat_clus_lba(v, te.cluster), 0x90, &other, 1);
    v = rig_remount(&r, v);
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
    dm_fat_dirent was, e;
    CHECK(dm_fat_lookup(v, k_cfg1, &was));
    delete_file(&r, v, k_cfg1);
    // the end of the folder is there now, with something left over behind it: that must not come back
    uint8_t end = 0, left = 'X';
    rig_poke(&r, was.ent_lba, was.ent_off, &end, 1);
    rig_poke(&r, was.ent_lba, was.ent_off + 32, &left, 1);
    v = rig_remount(&r, v);
    dm_cs_init(&cs, &r.bd);
    CHECK(!dm_fix_plan_twin(v, &cs, k_cfg1, k_cfg0, &creates, why, sizeof(why)));
    CHECK_STR(why, "The folder /shared1 has no free entry.");
    dm_cs_free(&cs);
    rig_poke(&r, was.ent_lba, was.ent_off + 32, &end, 1);
    v = rig_remount(&r, v);
    CHECK(!dm_fat_lookup(v, k_cfg1, &e));
    dm_cs_init(&cs, &r.bd);
    CHECK(dm_fix_plan_twin(v, &cs, k_cfg1, k_cfg0, &creates, why, sizeof(why)));
    CHECK(creates);
    CHECK_EQ(rig_apply(&r, &cs, v, DM_DEV_NAND, &rep), DM_TX_OK);
    dm_cs_free(&cs);
    v = rig_remount(&r, v);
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
    v = rig_remount(&r, v);
    dm_cs_init(&cs, &r.bd);
    CHECK(!dm_fix_plan_twin(v, &cs, k_cfg1, k_cfg0, &creates, why, sizeof(why)));
    CHECK(why[0] != 0);
    dm_cs_free(&cs);
    free(v);
    rig_close(&r);
}

// ---------------------------------------------------------------------------
// clock helpers used by the clock repair

const tt_case fatfix_tests[] = {
    TT_CASE(test_fix_fat_sync), TT_CASE(test_fix_dirty), TT_CASE(test_fix_fsinfo_backup),
    TT_CASE(test_fix_lost), TT_CASE(test_fix_twin), { NULL, NULL },
};
