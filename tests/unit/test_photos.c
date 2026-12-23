// DS Medic - unit tests: the photos in a DSi's internal memory.
// SPDX-License-Identifier: MIT
#include <stdlib.h>

#include "photos.h"
#include "tt.h"

typedef struct
{
    int n, stop_at;
    char names[8][40];
    dm_fat_dirent last;
} seen;

static bool note(void *ctx, const char *folder, const dm_fat_dirent *photo)
{
    seen *s = ctx;
    if (s->n < 8)
        snprintf(s->names[s->n], sizeof(s->names[0]), "%s/%.24s", folder, photo->name);
    s->last = *photo;
    return ++s->n != s->stop_at;
}

static void test_photos(void)
{
    tt_img img;
    dm_blockdev bd;
    dm_fat *v = malloc(sizeof(*v));
    if (!v || !tt_img_open(&img, tt_path("dsinand.img"), false))
    {
        CHECK(!"dsinand.img missing (make testimg)");
        free(v);
        return;
    }
    tt_img_bd(&img, &bd);
    CHECK_EQ(dm_photos_mount(v, &bd), DM_FAT_OK);
    CHECK_EQ(dm_photos_each(v, NULL, NULL), 3);
    seen s = { 0 };
    CHECK_EQ(dm_photos_each(v, note, &s), 3);
    CHECK_EQ(s.n, 3);
    CHECK_STR(s.names[0], "100NIN02/HNI_0001.JPG");
    CHECK_STR(s.names[2], "100NIN02/HNI_0003.JPG");
    CHECK_EQ(s.last.size, 20000);
    // stopped after the second
    seen two = { .stop_at = 2 };
    CHECK_EQ(dm_photos_each(v, note, &two), 2);
    CHECK_EQ(two.n, 2);

    // the folder with the photos cannot be read, then the partition itself
    img.bad_lo = s.last.ent_lba;
    img.bad_hi = img.bad_lo + 1;
    seen none = { 0 };
    CHECK_EQ(dm_photos_each(v, note, &none), 0);
    CHECK_EQ(dm_photos_mount(v, &bd), DM_FAT_OK);
    img.bad_lo = v->part_lba;
    img.bad_hi = img.bad_lo + 1;
    CHECK_EQ(dm_photos_mount(v, &bd), DM_FAT_E_IO);
    img.bad_lo = 0;
    img.bad_hi = 1;
    CHECK_EQ(dm_photos_mount(v, &bd), DM_FAT_E_IO);
    img.bad_hi = 0;

    // a blank partition table: where it always is
    static const uint8_t k_blank[512];
    tt_img_patch(&img, 0, k_blank);
    CHECK_EQ(dm_photos_mount(v, &bd), DM_FAT_OK);
    CHECK_EQ(dm_photos_each(v, NULL, NULL), 3);
    tt_img_close(&img);
    free(v);
}

static void test_photo_names(void)
{
    static const struct
    {
        const char *name;
        int number, again;
        const char *want;
    } k[] = {
        { "HNI_0001.JPG", 1, 0, "HNI_0001.JPG" },
        { "HNI_0001.JPG", 1, 2, "HNI_0001_2.JPG" },
        { "My-photo~1.jpg", 4, 13, "My-photo~1_13.jpg" },
        { "../../boot.jpg", 5, 0, "photo_5.jpg" }, // from a damaged file system
        { "a b.jpg", 6, 0, "photo_6.jpg" },
        { "x?.jpg", 7, 3, "photo_7_3.jpg" },
        { ".jpg", 8, 0, "photo_8.jpg" },
        { "", 9, 0, "photo_9.jpg" },
        { "a.b.jpg", 10, 0, "photo_10.jpg" },
        { "a-name-that-is-much-too-long-for-this.jpg", 11, 0, "photo_11.jpg" },
    };
    for (size_t i = 0; i < DM_ARRAY_LEN(k); i++)
    {
        char out[40];
        dm_photo_name(out, sizeof(out), k[i].name, k[i].number, k[i].again);
        CHECK_STR(out, k[i].want);
    }
}

const tt_case photo_tests[] = { TT_CASE(test_photos), TT_CASE(test_photo_names), { NULL, NULL } };
