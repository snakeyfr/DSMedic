// DS Medic - FAT reader / checker tests against mkfs.fat + mtools images.
// SPDX-License-Identifier: MIT
#include <stdlib.h>

#include "dm_fat.h"
#include "hash.h"
#include "tt.h"

static int verify_manifest(dm_fat *v, const char *manifest, int *nfiles, int *ndirs)
{
    FILE *f = fopen(manifest, "r");
    CHECK(f != NULL);
    if (!f)
        return 0;
    char line[512];
    int ok = 0;
    *nfiles = *ndirs = 0;
    while (fgets(line, sizeof(line), f))
    {
        line[strcspn(line, "\n")] = 0;
        if (line[0] == 'D')
        {
            (*ndirs)++;
            dm_fat_dirent e;
            bool found = dm_fat_lookup(v, line + 2, &e);
            CHECK(found);
            CHECK(found && (e.attr & DM_ATTR_DIR));
            ok += found;
        }
        else if (line[0] == 'F')
        {
            (*nfiles)++;
            // "F <path with spaces> <size> <crc>": parse from the right
            char *crc_s = strrchr(line, ' ');
            *crc_s = 0;
            char *size_s = strrchr(line, ' ');
            *size_s = 0;
            const char *path = line + 2;
            uint32_t size = (uint32_t)strtoul(size_s + 1, NULL, 10);
            uint32_t crc = (uint32_t)strtoul(crc_s + 1, NULL, 16);
            dm_fat_dirent e;
            bool found = dm_fat_lookup(v, path, &e);
            if (!found)
                fprintf(stderr, "  missing %s\n", path);
            CHECK(found);
            if (!found)
                continue;
            CHECK_EQ(e.size, size);
            uint8_t *buf = (uint8_t *)malloc(size + 1);
            int32_t got = dm_fat_read(v, &e, 0, buf, size);
            CHECK_EQ(got, (int32_t)size);
            CHECK_EQ(dm_crc32(buf, size), crc);
            // unaligned partial read in the middle
            if (size > 1500)
            {
                uint8_t part[700];
                CHECK_EQ(dm_fat_read(v, &e, 777, part, sizeof(part)), (int32_t)sizeof(part));
                CHECK(memcmp(part, buf + 777, sizeof(part)) == 0);
            }
            free(buf);
            ok++;
        }
    }
    fclose(f);
    return ok;
}

static void check_clean_image(const char *name, dm_fs_type type, const char *label, uint32_t cluster)
{
    tt_img img;
    if (!tt_img_open(&img, tt_path(name), false))
    {
        CHECK(0);
        return;
    }
    dm_blockdev bd;
    tt_img_bd(&img, &bd);
    dm_fat *v = (dm_fat *)malloc(sizeof(dm_fat));
    dm_mbr mbr;
    CHECK_EQ(dm_fat_mount_auto(v, &bd, &mbr), DM_FAT_OK);
    CHECK_EQ(v->type, type);
    CHECK_STR(v->label, label);
    CHECK_EQ(v->cluster_bytes, cluster);

    char man[300];
    snprintf(man, sizeof(man), "%s.manifest", tt_path(name));
    int nf, nd;
    verify_manifest(v, man, &nf, &nd);

    dm_chk_result r;
    CHECK(dm_fat_check(v, NULL, &r));
    CHECK_EQ(r.files, nf);
    CHECK_EQ(r.dirs, nd);
    CHECK_EQ(r.cross_links + r.bad_chains + r.loops + r.size_mismatch + r.bad_entries + r.lost_clusters + r.dir_errors, 0);
    CHECK(r.lost_checked);

    dm_fat_usage u;
    CHECK(dm_fat_count(v, &u, NULL, NULL));
    CHECK_EQ(u.free_clusters + u.used_clusters + u.bad_clusters + u.reserved_clusters, v->num_clusters);
    CHECK(u.used_clusters > 0);

    bool clean = false, noerr = false;
    if (type != DM_FS_FAT12)
    {
        CHECK(dm_fat_dirty_flags(v, &clean, &noerr));
        CHECK(clean && noerr);
    }
    CHECK_EQ(dm_fat_compare_copies(v, 1, NULL, NULL), 0);
    if (type == DM_FS_FAT32)
    {
        dm_fsinfo fi;
        CHECK(dm_fat_fsinfo(v, &fi));
        CHECK(fi.sig_ok);
        CHECK_EQ(dm_fat_backup_boot_ok(v), 1);
    }
    dm_section s;
    sec_init(&s, "t", "t");
    dm_fat_describe(v, &s);
    dm_chk_report(&r, &s);
    sec_finish(&s);
    CHECK_EQ(s.n_warn + s.n_fail, 0);
    CHECK(tt_find(&s, "consistent") == ST_PASS);
    sec_free(&s);
    free(v);
    tt_img_close(&img);
}

static void test_fat12(void)
{
    check_clean_image("fat12.img", DM_FS_FAT12, "DSMTEST12", 2048);
}
static void test_fat16(void)
{
    check_clean_image("fat16.img", DM_FS_FAT16, "DSMTEST16", 2048);
}
static void test_fat32(void)
{
    check_clean_image("fat32.img", DM_FS_FAT32, "DSMTEST32", 32768);
}

static void test_mbr(void)
{
    tt_img img;
    if (!tt_img_open(&img, tt_path("fat32.img"), false))
        return;
    uint8_t s[512];
    dm_blockdev bd;
    tt_img_bd(&img, &bd);
    CHECK(dm_bd_read(&bd, 0, 1, s));
    dm_mbr m;
    CHECK(dm_mbr_parse(s, &m));
    CHECK_EQ(m.nparts, 1);
    CHECK_EQ(m.p[0].type, 0x0C);
    CHECK_EQ(m.p[0].lba, 8192);
    CHECK(!dm_is_vbr(s));
    CHECK_STR(dm_part_type_name(0x0C), "FAT32 (LBA)");
    tt_img_close(&img);

    if (!tt_img_open(&img, tt_path("fat12.img"), false))
        return;
    tt_img_bd(&img, &bd);
    CHECK(dm_bd_read(&bd, 0, 1, s));
    CHECK(dm_is_vbr(s));
    tt_img_close(&img);
}

static void test_exfat(void)
{
    tt_img img;
    if (!tt_img_open(&img, tt_path("exfat.img"), false))
        return;
    dm_blockdev bd;
    tt_img_bd(&img, &bd);
    dm_fat v;
    CHECK_EQ(dm_fat_mount_auto(&v, &bd, NULL), DM_FAT_E_EXFAT);
    CHECK_EQ(v.type, DM_FS_EXFAT);
    tt_img_close(&img);
}

// ---- corruption tests on a RAM copy of the FAT16 image -------------------

static void set_fat16(tt_img *img, dm_fat *v, uint32_t c, uint16_t val, int copy_mask)
{
    for (int k = 0; k < v->num_fats; k++)
        if (copy_mask & (1 << k))
            dm_wr16le(img->mem + ((uint64_t)v->fat_lba + (uint64_t)k * v->fat_size) * 512 + c * 2, val);
    v->cache_valid = false;
}

static uint16_t get_fat16(tt_img *img, dm_fat *v, uint32_t c)
{
    return dm_rd16le(img->mem + (uint64_t)v->fat_lba * 512 + c * 2);
}

static void test_fat_corruption(void)
{
    tt_img img;
    if (!tt_img_open(&img, tt_path("fat16.img"), true))
        return;
    dm_blockdev bd;
    tt_img_bd(&img, &bd);
    dm_fat *v = (dm_fat *)malloc(sizeof(dm_fat));
    CHECK_EQ(dm_fat_mount_auto(v, &bd, NULL), DM_FAT_OK);
    dm_fat_dirent big, readme;
    CHECK(dm_fat_lookup(v, "/BIG/CHUNKY~1.DAT", &big) || dm_fat_lookup(v, "/big/chunky file.dat", &big));
    CHECK(dm_fat_lookup(v, "/readme.txt", &readme));
    dm_chk_result r;

    // 1. broken chain: second cluster of the big file becomes "free"
    uint32_t c0 = big.cluster, c1 = get_fat16(&img, v, c0);
    uint16_t saved = get_fat16(&img, v, c1);
    uint16_t saved0 = get_fat16(&img, v, c0);
    set_fat16(&img, v, c0, 0, 3);
    CHECK(dm_fat_check(v, NULL, &r));
    CHECK(r.size_mismatch >= 1);
    CHECK(r.lost_clusters > 0);
    CHECK_EQ(r.lost_chains, 1);
    CHECK(r.first_problem[0] != 0);
    set_fat16(&img, v, c0, saved0, 3);

    // chain running into a free cluster
    set_fat16(&img, v, c1, 0, 3);
    CHECK(dm_fat_check(v, NULL, &r));
    CHECK_EQ(r.bad_chains, 1);
    CHECK(r.size_mismatch >= 1);
    set_fat16(&img, v, c1, saved, 3);
    CHECK(dm_fat_check(v, NULL, &r));
    CHECK_EQ(r.bad_chains + r.size_mismatch + r.lost_clusters, 0);

    // 2. cross-link: README's only cluster now continues into the big file
    uint16_t rsaved = get_fat16(&img, v, readme.cluster);
    set_fat16(&img, v, readme.cluster, (uint16_t)c1, 3);
    CHECK(dm_fat_check(v, NULL, &r));
    CHECK(r.cross_links >= 1);
    set_fat16(&img, v, readme.cluster, rsaved, 3);

    // 3. lost cluster: allocate a free cluster nobody references
    uint32_t freec = 0;
    for (uint32_t c = v->num_clusters; c > 2; c--)
        if (get_fat16(&img, v, c) == 0)
        {
            freec = c;
            break;
        }
    CHECK(freec != 0);
    set_fat16(&img, v, freec, 0xFFFF, 3);
    CHECK(dm_fat_check(v, NULL, &r));
    CHECK_EQ(r.lost_clusters, 1);
    CHECK_EQ(r.lost_chains, 1);
    dm_section s;
    sec_init(&s, "t", "t");
    dm_chk_report(&r, &s);
    sec_finish(&s);
    CHECK(tt_find(&s, "lost cluster") == ST_WARN);
    CHECK_EQ(s.n_warn, 1);
    CHECK_EQ(s.n_fail, 0);
    sec_free(&s);

    // 4. bad cluster mark
    set_fat16(&img, v, freec, 0xFFF7, 3);
    CHECK(dm_fat_check(v, NULL, &r));
    CHECK_EQ(r.bad_clusters, 1);
    CHECK_EQ(r.lost_clusters, 0);
    set_fat16(&img, v, freec, 0, 3);

    // 5. loop: big file's second cluster points back to the first
    set_fat16(&img, v, c1, (uint16_t)c0, 3);
    CHECK(dm_fat_check(v, NULL, &r));
    CHECK(r.cross_links + r.loops >= 1);
    set_fat16(&img, v, c1, saved, 3);

    // 6. FAT copies differ (only copy 2 modified)
    set_fat16(&img, v, freec, 0xFFFF, 2);
    CHECK_EQ(dm_fat_compare_copies(v, 1, NULL, NULL), 1);
    set_fat16(&img, v, freec, 0, 2);
    CHECK_EQ(dm_fat_compare_copies(v, 1, NULL, NULL), 0);

    // 7. dirty / error flags in FAT[1]
    uint16_t f1 = get_fat16(&img, v, 1);
    set_fat16(&img, v, 1, (uint16_t)(f1 & ~0x8000), 3);
    bool clean, noerr;
    CHECK(dm_fat_dirty_flags(v, &clean, &noerr));
    CHECK(!clean && noerr);
    set_fat16(&img, v, 1, (uint16_t)(f1 & ~0x4000), 3);
    CHECK(dm_fat_dirty_flags(v, &clean, &noerr));
    CHECK(clean && !noerr);
    set_fat16(&img, v, 1, f1, 3);

    // 8. unreadable folder (I/O error on the /many directory's first sector)
    dm_fat_dirent many;
    CHECK(dm_fat_lookup(v, "/many", &many));
    uint32_t lba = v->data_lba + (many.cluster - 2) * v->sec_per_clus;
    img.bad_lo = lba;
    img.bad_hi = lba + 1;
    CHECK(dm_fat_check(v, NULL, &r));
    CHECK(r.dir_errors >= 1);
    img.bad_lo = img.bad_hi = 0;

    // ... and of the first FAT: the second one takes over, unless somebody asks for this one alone
    img.bad_lo = v->fat_lba;
    img.bad_hi = v->fat_lba + 1;
    dm_fat_drop_cache(v);
    CHECK_EQ(dm_fat_next(v, many.cluster, 0), DM_FAT_ERR);
    v->one_copy = true;
    CHECK_EQ(dm_fat_follow(v, many.cluster), DM_FAT_ERR);
    CHECK_EQ(v->active_copy, 0);
    v->one_copy = false;
    CHECK(dm_fat_clus_ok(v, dm_fat_follow(v, many.cluster)) || dm_fat_is_eoc(dm_fat_follow(v, many.cluster)));
    CHECK_EQ(v->active_copy, 1);
    CHECK(dm_fat_check(v, NULL, &r));
    CHECK_EQ(r.dir_errors + r.bad_chains, 0);
    img.bad_lo = img.bad_hi = 0;
    v->active_copy = 0;
    dm_fat_drop_cache(v);

    // 9. a file entry pointing outside the volume
    // locate README's directory entry in the root and patch its cluster
    uint8_t *root = img.mem + (uint64_t)v->root_lba * 512;
    for (int i = 0; i < v->root_entries; i++)
    {
        uint8_t *e = root + i * 32;
        if (memcmp(e, "README  TXT", 11) == 0)
        {
            dm_wr16le(e + 26, 0xFFF0);
            break;
        }
    }
    CHECK(dm_fat_check(v, NULL, &r));
    CHECK(r.bad_entries >= 1);
    CHECK(r.lost_clusters >= 1); // README's real cluster is now orphaned

    free(v);
    tt_img_close(&img);
}

// A file with a sector that cannot be read: what comes before it is returned, and an error from then on.
static void test_file_with_bad_sector(void)
{
    enum
    {
        PIECE = 7 * 512 + 100 // so that some reads start in the middle of a sector
    };
    tt_img img;
    if (!tt_img_open(&img, tt_path("fat16.img"), true))
        return;
    dm_blockdev bd;
    tt_img_bd(&img, &bd);
    dm_fat *v = (dm_fat *)malloc(sizeof(dm_fat));
    dm_fat_dirent big;
    dm_fat_file f;
    CHECK_EQ(dm_fat_mount_auto(v, &bd, NULL), DM_FAT_OK);
    CHECK(dm_fat_lookup(v, "/BIG/CHUNKY~1.DAT", &big) || dm_fat_lookup(v, "/big/chunky file.dat", &big));
    const uint32_t clusters[] = { big.cluster, dm_fat_next(v, big.cluster, 0) };
    const uint32_t per = v->sec_per_clus, two = 2 * per * 512;
    CHECK(big.size > two);
    uint8_t *want = malloc(two), *got = malloc(two + PIECE);
    dm_fat_fopen(v, &big, &f);
    CHECK_EQ(dm_fat_fread(&f, want, two), (int32_t)two);

    for (uint32_t bad = 0; bad < 2 * per; bad++)
        for (uint32_t piece = PIECE; piece <= two; piece += two - PIECE)
        {
            img.bad_lo = dm_fat_clus_lba(v, clusters[bad / per]) + bad % per;
            img.bad_hi = img.bad_lo + 1;
            v->io_errors = 0;
            memset(got, 0, two);
            dm_fat_fopen(v, &big, &f);
            uint32_t have = 0;
            int32_t n;
            while (have < two && (n = dm_fat_fread(&f, got + have, piece)) > 0)
                have += (uint32_t)n;
            CHECK_EQ(have, bad * 512);
            CHECK(memcmp(got, want, have) == 0);
            CHECK_EQ(dm_fat_fread(&f, got, piece), -1);
            CHECK_EQ(v->io_errors, 1);
        }
    img.bad_lo = img.bad_hi = 0;
    free(want);
    free(got);
    free(v);
    tt_img_close(&img);
}

static bool cancel_cb(void *ctx, int pct, const char *what)
{
    (void)pct;
    (void)what;
    int *n = (int *)ctx;
    return ++(*n) < 3;
}

static void test_fat_cancel(void)
{
    tt_img img;
    if (!tt_img_open(&img, tt_path("fat16.img"), false))
        return;
    dm_blockdev bd;
    tt_img_bd(&img, &bd);
    dm_fat *v = (dm_fat *)malloc(sizeof(dm_fat));
    CHECK_EQ(dm_fat_mount_auto(v, &bd, NULL), DM_FAT_OK);
    int n = 0;
    dm_chk_opts o = { .cb = cancel_cb, .ctx = &n };
    dm_chk_result r;
    CHECK(!dm_fat_check(v, &o, &r));
    CHECK(r.cancelled);
    // limits: tiny bitmap budget disables the lost-cluster scan
    dm_chk_opts o2 = { .max_bitmap = 16 };
    CHECK(dm_fat_check(v, &o2, &r));
    CHECK(!r.lost_checked);
    // directory limit truncates
    dm_chk_opts o3 = { .max_dirs = 2 };
    CHECK(dm_fat_check(v, &o3, &r));
    CHECK(r.truncated);
    free(v);
    tt_img_close(&img);
}

const tt_case fat_tests[] = {
    TT_CASE(test_mbr), TT_CASE(test_fat12), TT_CASE(test_fat16), TT_CASE(test_fat32),
    TT_CASE(test_exfat), TT_CASE(test_fat_corruption), TT_CASE(test_fat_cancel),
    TT_CASE(test_file_with_bad_sector), { NULL, NULL },
};
