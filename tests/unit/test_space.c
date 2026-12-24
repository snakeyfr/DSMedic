// DS Medic - unit tests: Card Space.
// SPDX-License-Identifier: MIT
#include <stdlib.h>

#include "space.h"
#include "tt.h"

static uint32_t used_clusters(dm_fat *v)
{
    dm_fat_usage u;
    return dm_fat_count(v, &u, NULL, NULL) ? u.used_clusters : 0;
}

static const dm_space_item *item(const dm_space *s, const char *name)
{
    for (int i = 0; i < s->n; i++)
        if (!strcmp(s->item[i].name, name))
            return &s->item[i];
    return NULL;
}

// On a healthy card every cluster in use belongs to a file or a folder, so both ways of counting must agree.
static void check_image(const char *name)
{
    tt_img img;
    if (!tt_img_open(&img, tt_path(name), true))
        return;
    dm_blockdev bd;
    tt_img_bd(&img, &bd);
    dm_fat *v = malloc(sizeof(*v));
    dm_space *s = malloc(sizeof(*s)), *sub = malloc(sizeof(*sub));
    CHECK_EQ(dm_fat_mount_auto(v, &bd, NULL), DM_FAT_OK);
    dm_chk_result r;
    CHECK(dm_fat_check(v, NULL, &r));
    CHECK(dm_space_folder(v, 0, NULL, NULL, s));
    CHECK(!s->incomplete);
    CHECK_EQ(s->files, r.files);
    CHECK_EQ(s->bytes % v->cluster_bytes, 0);
    uint32_t clusters = (uint32_t)(s->bytes / v->cluster_bytes);
    CHECK(clusters < used_clusters(v) && clusters + 3 * (r.dirs + 1) >= used_clusters(v)); // the rest are folders
    uint32_t files = 0;
    for (int i = 0; i < s->n; i++)
    {
        const dm_space_item *it = &s->item[i];
        files += it->files;
        CHECK(i == 0 || s->item[i - 1].bytes >= it->bytes);
        CHECK(strcmp(it->name, ".") != 0 && strcmp(it->name, "..") != 0);
        if (!it->dir)
            continue;
        CHECK(dm_space_folder(v, it->cluster, NULL, NULL, sub)); // inside it, there is as much as the folder said
        CHECK_EQ(sub->bytes, it->bytes);
        CHECK_EQ(sub->files, it->files);
    }
    CHECK(s->more > 0 || files == s->files);
    free(sub);
    free(s);
    free(v);
    tt_img_close(&img);
}

static void test_space_images(void)
{
    check_image("fat12.img");
    check_image("fat16.img");
    check_image("fat32.img");
    check_image("fat32_small.img");
}

// A damaged card: a folder that leads back to the one it is in, one that starts nowhere, and one that cannot be read.
static void test_space_damaged(void)
{
    tt_img img;
    if (!tt_img_open(&img, tt_path("fat16.img"), true))
        return;
    dm_blockdev bd;
    tt_img_bd(&img, &bd);
    dm_fat *v = malloc(sizeof(*v));
    dm_space *s = malloc(sizeof(*s));
    CHECK_EQ(dm_fat_mount_auto(v, &bd, NULL), DM_FAT_OK);
    dm_fat_dirent big, file;
    CHECK(dm_fat_lookup(v, "/big", &big) && (big.attr & DM_ATTR_DIR));
    CHECK(dm_fat_lookup(v, "/readme.txt", &file));
    uint8_t *entry = img.mem + (uint64_t)file.ent_lba * 512 + file.ent_off, before[32];
    memcpy(before, entry, 32);

    // round in circles: a file inside /big becomes a folder that is /big itself
    dm_fat_dir d;
    dm_fat_dirent e;
    CHECK(dm_fat_opendir(v, big.cluster, &d));
    while (dm_fat_readdir(&d, &e) == 1 && (e.attr & DM_ATTR_DIR))
        ;
    uint8_t *inside = img.mem + (uint64_t)e.ent_lba * 512 + e.ent_off, saved[32];
    memcpy(saved, inside, 32);
    inside[11] = DM_ATTR_DIR;
    dm_wr16le(inside + 26, (uint16_t)big.cluster);
    CHECK(dm_space_folder(v, 0, NULL, NULL, s));
    CHECK(s->incomplete);
    memcpy(inside, saved, 32);

    // the readme becomes a folder that starts outside of the card
    entry[11] = DM_ATTR_DIR;
    dm_wr16le(entry + 26, 0xFFEE);
    CHECK(dm_space_folder(v, 0, NULL, NULL, s));
    CHECK(s->incomplete);
    const dm_space_item *it = item(s, file.name);
    CHECK(it && it->dir && it->files == 0 && it->bytes == 0);
    memcpy(entry, before, 32);

    // /big cannot be read: the rest of the card still counts
    img.bad_lo = dm_fat_clus_lba(v, big.cluster);
    img.bad_hi = img.bad_lo + v->sec_per_clus;
    CHECK(dm_space_folder(v, 0, NULL, NULL, s));
    CHECK(s->incomplete && s->files > 0);
    img.bad_lo = img.bad_hi = 0;
    CHECK(dm_space_folder(v, 0, NULL, NULL, s));
    CHECK(!s->incomplete);

    tt_stop stop = { .stop_at = 1 };
    CHECK(!dm_space_folder(v, 0, tt_stop_cb, &stop, s)); // B
    free(s);
    free(v);
    tt_img_close(&img);
}

const tt_case space_tests[] = { TT_CASE(test_space_images), TT_CASE(test_space_damaged), { NULL, NULL } };
