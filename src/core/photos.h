// DS Medic - the photos in a DSi's internal memory.
//
// The camera keeps them on the NAND's second partition (FAT12), in folders of
// /photo/DCIM: /photo/DCIM/100NIN02/HNI_0001.JPG. This only reads them.
// SPDX-License-Identifier: MIT
#ifndef DM_PHOTOS_H
#define DM_PHOTOS_H

#include "dm_fat.h"

// Mounts the partition with the photos. DM_FAT_OK, or what is wrong with it.
int dm_photos_mount(dm_fat *v, const dm_blockdev *nand);

// Calls fn (may be NULL) for each photo, until it returns false. Returns how
// many there were up to then, or -1 when the folders cannot be read. folder is
// the name of its folder ("100NIN02"), "other" when that is no plain name.
typedef bool (*dm_photo_fn)(void *ctx, const char *folder, const dm_fat_dirent *photo);
int dm_photos_each(dm_fat *v, dm_photo_fn fn, void *ctx);

// The name for a copy on the card: the photo's own when it is one that every
// file system takes, else "photo_12.jpg". again: 0, or the number of another
// photo that has the same name ("HNI_0001_2.JPG").
void dm_photo_name(char *out, size_t len, const char *name, int number, int again);

#endif // DM_PHOTOS_H
