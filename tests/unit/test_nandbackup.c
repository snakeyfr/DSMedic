// DS Medic - the check of a NAND backup, on the synthetic NAND image. The
// "encryption" is a key stream made up here: the check only needs that the
// same one was used for the NAND and for the backup.
// SPDX-License-Identifier: MIT
#include <stdlib.h>

#include "dsinand.h"
#include "hash.h"
#include "nandbackup.h"
#include "tt.h"

#define PATCHES 8

typedef struct
{
    uint32_t key;    // whose console
    uint32_t bad_at; // this sector cannot be read, 0 = all can
    int n;           // sectors with other contents (decrypted)
    uint32_t at[PATCHES];
    uint8_t data[PATCHES][512];
} dev;

static tt_img g_img;   // the decrypted NAND, in RAM
static uint8_t *g_raw; // and encrypted for console 1

static uint64_t key_word(uint32_t key, uint32_t sector, uint32_t i)
{
    uint64_t x = ((uint64_t)key << 32 | sector) * 0x9E3779B97F4A7C15ull + i;
    x ^= x >> 29;
    return x * 0xBF58476D1CE4E5B9ull;
}

static void encrypt(uint32_t key, uint32_t sector, const uint8_t *in, uint8_t *out)
{
    for (uint32_t i = 0; i < 64; i++)
    {
        uint64_t w;
        memcpy(&w, in + i * 8, 8);
        w ^= key_word(key, sector, i);
        memcpy(out + i * 8, &w, 8);
    }
}

static bool read_dev(const dev *d, uint32_t sector, uint32_t count, uint8_t *out, bool encrypted)
{
    if ((d->bad_at && d->bad_at >= sector && d->bad_at < sector + count) ||
        (uint64_t)(sector + count) * 512 > g_img.size)
        return false;
    if (encrypted && d->key != 1)
        for (uint32_t s = 0; s < count; s++)
            encrypt(d->key, sector + s, g_img.mem + (size_t)(sector + s) * 512, out + s * 512);
    else
        memcpy(out, (encrypted ? g_raw : g_img.mem) + (size_t)sector * 512, (size_t)count * 512);
    for (int i = 0; i < d->n; i++)
        if (d->at[i] >= sector && d->at[i] < sector + count)
        {
            uint8_t *to = out + (size_t)(d->at[i] - sector) * 512;
            if (encrypted)
                encrypt(d->key, d->at[i], d->data[i], to);
            else
                memcpy(to, d->data[i], 512);
        }
    return true;
}

static bool read_plain(void *ctx, uint32_t sector, uint32_t count, void *buf)
{
    return read_dev(ctx, sector, count, buf, false);
}

static bool read_raw(void *ctx, uint32_t sector, uint32_t count, void *buf)
{
    return read_dev(ctx, sector, count, buf, true);
}

static void patch(dev *d, uint32_t sector, int fill)
{
    d->at[d->n] = sector;
    memset(d->data[d->n++], fill, 512);
}

static dm_nb_result g_r;
static const uint8_t k_footer[64] = "DSi eMMC CID/CPU"; // what a tool may add after the last sector

// Checks the backup (sectors long) against the NAND.
static dm_nb_verdict check(dev *nand, dev *backup, uint32_t sectors, const uint8_t *sha1, tt_stop *stop)
{
    const uint32_t size = (uint32_t)(g_img.size / 512);
    const dm_blockdev file = { read_raw, backup, sectors, NULL };
    const dm_blockdev raw = { read_raw, nand, size, NULL };
    const dm_blockdev plain = { read_plain, nand, size, NULL };
    const dm_nb_in in = { &file, &raw, &plain, k_footer, sizeof(k_footer), sha1, stop ? tt_stop_cb : NULL, stop };
    dm_nb_verdict v = dm_nand_backup_check(&in, &g_r);
    CHECK_EQ(v, g_r.verdict);
    CHECK(v == DM_NB_OLDER || (g_r.why[0] != 0) == (v == DM_NB_DAMAGED));
    return v;
}

// The first sector of a file's contents on the system partition.
static uint32_t sector_of(const char *path)
{
    dev nand = { .key = 1 };
    const dm_blockdev plain = { read_plain, &nand, (uint32_t)(g_img.size / 512), NULL };
    dm_fat *v = malloc(sizeof(*v));
    dm_fat_dirent e;
    uint32_t s = 0;
    if (dm_fat_mount(v, &plain, DM_DSI_P0_LBA, DM_DSI_P0_SIZE) == DM_FAT_OK && dm_fat_lookup(v, path, &e))
        s = dm_fat_clus_lba(v, e.cluster);
    free(v);
    CHECK(s != 0);
    return s;
}

static bool open_image(void)
{
    if (g_raw)
        return true;
    if (!tt_img_open(&g_img, tt_path("dsinand.img"), true) || !(g_raw = malloc(g_img.size)))
    {
        CHECK(!"dsinand.img missing (make testimg)");
        return false;
    }
    for (uint32_t s = 0; s < g_img.size / 512; s++)
        encrypt(1, s, g_img.mem + (size_t)s * 512, g_raw + (size_t)s * 512);
    return true;
}

// The SHA-1 of the NAND alone, and of the whole file with the footer. Tools save one or the other.
static void sums(uint8_t nand[20], uint8_t whole[20])
{
    dm_sha1_ctx a, b;
    dm_sha1_init(&a);
    dm_sha1_update(&a, g_raw, g_img.size);
    b = a;
    dm_sha1_final(&a, nand);
    dm_sha1_update(&b, k_footer, sizeof(k_footer));
    dm_sha1_final(&b, whole);
}

// Each of these hashes 240 MB, so they are separate test cases that run at the same time.
static void test_exact_backup(void)
{
    if (!open_image())
        return;
    const uint32_t size = (uint32_t)(g_img.size / 512);
    CHECK_EQ(size, DM_DSI_NAND_240);
    dev nand = { .key = 1 }, copy = { .key = 1 };
    uint8_t sum[20], whole[20];
    sums(sum, whole);
    CHECK_EQ(check(&nand, &copy, size, NULL, NULL), DM_NB_EXACT);
    CHECK_EQ(g_r.sectors, size);
    CHECK_EQ(check(&nand, &copy, size, whole, NULL), DM_NB_EXACT);
    CHECK(g_r.sha1_ok);
}

static void test_exact_backup_other_places(void)
{
    if (!open_image())
        return;
    const uint32_t size = (uint32_t)(g_img.size / 512);
    dev nand = { .key = 1 }, copy = { .key = 1 };
    // a SHA-1 of something else does not matter for an exact copy
    CHECK_EQ(check(&nand, &copy, size, (const uint8_t *)"another file's hash!", NULL), DM_NB_EXACT);
    CHECK(!g_r.sha1_ok);

    // between the boot loader and the first partition: a footer that a tool put there, and the factory's notes
    patch(&copy, 0xFF800 / 512, 'F');
    patch(&copy, 0xFFA00 / 512, 'N');
    CHECK_EQ(check(&nand, &copy, size, NULL, NULL), DM_NB_EXACT);
    // without the unused end of the chip
    CHECK_EQ(check(&nand, &copy, DM_DSI_P1_LBA + DM_DSI_P1_SIZE, NULL, NULL), DM_NB_EXACT);
}

// The console was used since: a settings file and a photo have changed on the NAND.
static void used_since(dev *nand)
{
    patch(nand, sector_of("/shared1/TWLCFG0.dat"), 'c');
    patch(nand, DM_DSI_P1_LBA + DM_DSI_P1_SIZE - 1, 'p');
}

static void test_older_backup(void)
{
    if (!open_image())
        return;
    const uint32_t size = (uint32_t)(g_img.size / 512);
    dev nand = { .key = 1 }, copy = { .key = 1 };
    uint8_t sum[20], whole[20];
    sums(sum, whole);
    used_since(&nand);
    CHECK_EQ(check(&nand, &copy, size, NULL, NULL), DM_NB_OLDER);
    CHECK_EQ(g_r.changed_pct, 1);
    CHECK_EQ(g_r.titles, 12);
    CHECK_STR(g_r.why, "");
    CHECK_EQ(check(&nand, &copy, size, sum, NULL), DM_NB_OLDER);
    CHECK(g_r.sha1_ok);
}

static void test_older_backup_changed_later(void)
{
    if (!open_image())
        return;
    const uint32_t size = (uint32_t)(g_img.size / 512);
    dev nand = { .key = 1 }, copy = { .key = 1 };
    uint8_t sum[20], whole[20];
    sums(sum, whole);
    used_since(&nand);
    patch(&copy, 0xFF800 / 512, 'F'); // a place that does not matter, but it is not the file that was made
    CHECK_EQ(check(&nand, &copy, size, sum, NULL), DM_NB_DAMAGED);
    CHECK(strstr(g_r.why, "SHA-1") != NULL);
}

// Made when a settings file was blank, which has been repaired since: exactly as it was made is good enough.
static void test_older_backup_of_a_fault(void)
{
    if (!open_image())
        return;
    const uint32_t size = (uint32_t)(g_img.size / 512);
    dev nand = { .key = 1 }, copy = { .key = 1 };
    uint32_t at = sector_of("/shared1/TWLCFG1.dat");
    for (uint32_t i = 0; i < 8; i++)
        patch(&copy, at + i, 0);
    uint8_t sum[20], *b = malloc(64 * 512);
    dm_sha1_ctx sh;
    dm_sha1_init(&sh);
    for (uint32_t s = 0; b && s < size && read_dev(&copy, s, 64, b, true); s += 64)
        dm_sha1_update(&sh, b, 64 * 512);
    dm_sha1_final(&sh, sum);
    free(b);
    CHECK_EQ(check(&nand, &copy, size, sum, NULL), DM_NB_OLDER);
    CHECK(strstr(g_r.why, "TWLCFG1.dat") != NULL);
    // nobody knows whether the file is as it was made
    CHECK_EQ(check(&nand, &copy, size, NULL, NULL), DM_NB_DAMAGED);
}

static void test_backup_check_stopped(void)
{
    if (!open_image())
        return;
    const uint32_t size = (uint32_t)(g_img.size / 512);
    dev nand = { .key = 1 }, copy = { .key = 1 };
    used_since(&nand);
    // by the user, in the first part or later
    tt_stop stop = { 0, 100, false };
    CHECK_EQ(check(&nand, &copy, size, NULL, &stop), DM_NB_STOPPED);
    tt_stop later = { 0, 7690, false };
    CHECK_EQ(check(&nand, &copy, size, NULL, &later), DM_NB_STOPPED);
    CHECK(later.stopped);
}

static void test_bad_backups(void)
{
    if (!open_image())
        return;
    const uint32_t size = (uint32_t)(g_img.size / 512);
    dev nand = { .key = 1 }, copy = { .key = 2 };
    CHECK_EQ(check(&nand, &copy, size, NULL, NULL), DM_NB_FOREIGN);
    copy.key = 1;
    CHECK_EQ(check(&nand, &copy, 1000, NULL, NULL), DM_NB_CUT);
    CHECK_EQ(check(&nand, &copy, DM_DSI_P1_LBA + DM_DSI_P1_SIZE - 1, NULL, NULL), DM_NB_CUT);
    CHECK_EQ(check(&nand, &copy, 0, NULL, NULL), DM_NB_CUT);

    // the card or the NAND cannot read a sector
    copy.bad_at = 0x40005;
    CHECK_EQ(check(&nand, &copy, size, NULL, NULL), DM_NB_UNREADABLE);
    CHECK_EQ(g_r.bad_sector, 0x40000);
    copy.bad_at = 0;
    nand.bad_at = 0x40045;
    CHECK_EQ(check(&nand, &copy, size, NULL, NULL), DM_NB_NAND_ERROR);
    CHECK_EQ(g_r.bad_sector, 0x40040);
    nand.bad_at = 0;

    // another boot loader
    patch(&copy, 0x100, 'b');
    CHECK_EQ(check(&nand, &copy, size, NULL, NULL), DM_NB_DAMAGED);
    CHECK(strstr(g_r.why, "boot loader") != NULL);

    // damaged inside: a title, a settings file, one FAT copy, the start of the file system
    static const struct
    {
        const char *path;
        uint32_t sector;
        int fill;
        const char *why;
    } k_bad[] = {
        { "/title/00030017/484e4145/content/00000002.app", 0, 'x', "System Menu" },
        { "/shared1/TWLCFG1.dat", 0, 0, "TWLCFG1.dat" },
        { NULL, DM_DSI_P0_LBA + 34, 'f', "FAT" },          // this image has 32 reserved sectors
        { NULL, DM_DSI_P0_LBA, 0, "file system" },
    };
    for (size_t i = 0; i < DM_ARRAY_LEN(k_bad); i++)
    {
        copy.n = nand.n = 0;
        uint32_t at = k_bad[i].path ? sector_of(k_bad[i].path) : k_bad[i].sector;
        patch(&copy, at, k_bad[i].fill);
        dm_nb_verdict v = check(&nand, &copy, size, NULL, NULL);
        CHECK_EQ(v, DM_NB_DAMAGED);
        CHECK(strstr(g_r.why, k_bad[i].why) != NULL);
        if (!strstr(g_r.why, k_bad[i].why))
            fprintf(stderr, "    %s\n", g_r.why);
        // the NAND has the same damage, and something else has changed: a backup of the console as it is
        if (i < 3)
        {
            patch(&nand, at, k_bad[i].fill);
            patch(&nand, DM_DSI_P1_LBA + DM_DSI_P1_SIZE - 1, 'p');
            CHECK_EQ(check(&nand, &copy, size, NULL, NULL), DM_NB_OLDER);
        }
    }
    tt_img_close(&g_img);
    free(g_raw);
    g_raw = NULL;
}

// ---------------------------------------------------------------------------

typedef struct
{
    uint32_t start, sectors;
    bool table;
} fake_mbr;

static bool read_mbr(void *ctx, uint32_t sector, uint32_t count, void *buf)
{
    const fake_mbr *m = ctx;
    uint8_t *b = buf;
    memset(b, 0, count * 512);
    if (sector || !m->table)
        return true;
    b[0x1BE + 4] = 6;
    for (int i = 0; i < 4; i++)
    {
        b[0x1BE + 8 + i] = (uint8_t)(m->start >> (i * 8));
        b[0x1BE + 12 + i] = (uint8_t)(m->sectors >> (i * 8));
    }
    b[510] = 0x55;
    b[511] = 0xAA;
    return true;
}

static void test_nand_used(void)
{
    static const struct
    {
        uint32_t chip, start, sectors;
        bool table;
        uint32_t used;
    } k[] = {
        { DM_DSI_NAND_240, 0, 0, false, DM_DSI_NAND_240 },
        { DM_DSI_NAND_245, 0, 0, false, DM_DSI_NAND_245 },
        { 0x7FDB8000, 0x77E5D, 0x1A3, true, DM_DSI_NAND_240 },  // a chip of 1022.8 GB (melonDS)
        { 0xE90000, 0x77E5B, 0x2DA5, true, DM_DSI_NAND_245 },   // a chip that was replaced with a bigger one
        { 0xE90000, 0, 0, false, DM_DSI_NAND_240 },             // no partition table
        { 0xE90000, 0x10, 0x20, true, DM_DSI_NAND_240 },        // nonsense in it
        { 0xE90000, 0xF0000000, 0x7FFFFFFF, true, DM_DSI_NAND_240 },
        { 0x10000, 0, 0, false, 0x10000 },                      // a small chip has no more than that
        { 0, 0x77E5D, 0x1A3, true, DM_DSI_NAND_240 },           // not known
    };
    for (size_t i = 0; i < DM_ARRAY_LEN(k); i++)
    {
        fake_mbr m = { k[i].start, k[i].sectors, k[i].table };
        const dm_blockdev bd = { read_mbr, &m, k[i].chip, NULL };
        CHECK_EQ(dm_nand_used(&bd), k[i].used);
    }
}

static void test_sha1_text(void)
{
    uint8_t h[20];
    CHECK(dm_sha1_text("A9993E364706816ABA3E25717850C26C9CD0D89D *nand.bin\n", h));
    CHECK(h[0] == 0xA9 && h[1] == 0x99 && h[19] == 0x9D);
    CHECK(dm_sha1_text("a9993e364706816aba3e25717850c26c9cd0d89d", h));
    CHECK(!dm_sha1_text("a9993e364706816aba3e25717850c26c9cd0d89", h));
    CHECK(!dm_sha1_text("", h));
    CHECK(!dm_sha1_text("not a hash, but long enough to be one, isn't it?", h));
}

// ---------------------------------------------------------------------------

typedef struct
{
    const char *dir, *name;
    uint32_t size; // 0 = a folder
} entry;

static const entry k_card[] = {
    { "/", "BOOT.NDS", 500000 },
    { "/", "_nds", 0 },
    { "/", "movie.dpg", 0xF100000 },              // as big as a NAND: the check finds out that it is none
    { "/", "nand.bin", 100u << 20 },              // cut short
    { "/", "roms", 0 },
    { "/", "DT1122334455667788", 0 },
    { "/", "dsi-1.mmc", 0xF000040 },
    { "/", "banner.bin", 9000 },
    { "/", "huge.bin", 0x20000000 },
    { "/", "DSMedic", 0 },
    { "/DSMedic", "nand_backup.bin", 0xF000040 },
    { "/DSMedic", "nand_backup.bin.sha1", 58 },
    { "/DSMedic", "NAND_incomplete_2.bin", 0xF000040 },
    { "/DSMedic", "undo.jnl", 1u << 20 },
    { "/DT1122334455667788", "nand.bin", 0xF580040 },
    { "/DT1122334455667788", "nand.bin.sha1", 51 },
    { "/_nds", "nand.bin", 0xF000000 },           // a folder of programs, not looked into
};

static bool card_stat(void *ctx, const char *path, uint32_t *size, bool *dir)
{
    (void)ctx;
    for (size_t i = 0; i < DM_ARRAY_LEN(k_card); i++)
    {
        char p[96];
        snprintf(p, sizeof(p), "%s/%s", k_card[i].dir[1] ? k_card[i].dir : "", k_card[i].name);
        if (!strcmp(p, path))
        {
            *size = k_card[i].size;
            *dir = !k_card[i].size;
            return true;
        }
    }
    return false;
}

static bool card_list(void *ctx, const char *dir, int idx, char *name, size_t len, uint32_t *size, bool *is_dir)
{
    (void)ctx;
    for (size_t i = 0; i < DM_ARRAY_LEN(k_card); i++)
        if (!strcmp(k_card[i].dir, dir) && idx-- == 0)
        {
            dm_strlcpy(name, k_card[i].name, len);
            *size = k_card[i].size;
            *is_dir = !k_card[i].size;
            return true;
        }
    return false;
}

static void test_find_files(void)
{
    const dm_vfs fs = { card_stat, NULL, card_list, NULL, NULL };
    dm_nb_file f[8];
    int n = dm_nand_backup_files(&fs, f, 8);
    CHECK_EQ(n, 5);
    CHECK_STR(f[0].path, "/dsi-1.mmc"); // by name, whatever the order on the card
    CHECK_STR(f[1].path, "/DSMedic/nand_backup.bin");
    CHECK_STR(f[2].path, "/DT1122334455667788/nand.bin");
    CHECK_STR(f[3].path, "/movie.dpg");
    CHECK_STR(f[4].path, "/nand.bin"); // not the right size: last
    CHECK_EQ(f[2].size, 0xF580040);
    CHECK_EQ(dm_nand_backup_files(&fs, f, 2), 2);
    for (int i = 0; i < n; i++)
        CHECK(!strstr(f[i].path, "ncomplete")); // DS Medic's own copy of a failing NAND is no backup
}

const tt_case nandbackup_tests[] = {
    TT_CASE(test_exact_backup),
    TT_CASE(test_exact_backup_other_places),
    TT_CASE(test_older_backup),
    TT_CASE(test_older_backup_changed_later),
    TT_CASE(test_older_backup_of_a_fault),
    TT_CASE(test_backup_check_stopped),
    TT_CASE(test_bad_backups),
    TT_CASE(test_nand_used),
    TT_CASE(test_sha1_text),
    TT_CASE(test_find_files),
    { NULL, NULL },
};
