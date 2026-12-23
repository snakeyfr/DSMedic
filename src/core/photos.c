// DS Medic - the photos in a DSi's internal memory.
// SPDX-License-Identifier: MIT
#include "photos.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "dsinand.h"

int dm_photos_mount(dm_fat *v, const dm_blockdev *nand)
{
    uint8_t s[512];
    dm_mbr m;
    uint32_t lba = DM_DSI_P1_LBA, sectors = DM_DSI_P1_SIZE; // where every DSi has it
    if (!dm_bd_read(nand, 0, 1, s))
        return DM_FAT_E_IO;
    if (dm_mbr_parse(s, &m) && m.p[1].type && m.p[1].sectors)
    {
        lba = m.p[1].lba;
        sectors = m.p[1].sectors;
    }
    return dm_fat_mount(v, nand, lba, sectors);
}

static bool is_photo(const dm_fat_dirent *e)
{
    size_t l = strlen(e->name);
    return !(e->attr & DM_ATTR_DIR) && l > 4 && strcasecmp(e->name + l - 4, ".jpg") == 0;
}

// Letters, digits and _ - ~ only: a damaged file system can have anything in a name.
static bool plain(const char *s, size_t n)
{
    for (size_t i = 0; i < n; i++)
        if (!isalnum((unsigned char)s[i]) && !strchr("_-~", s[i]))
            return false;
    return n > 0;
}

int dm_photos_each(dm_fat *v, dm_photo_fn fn, void *ctx)
{
    dm_fat_dirent top;
    if ((!dm_fat_lookup(v, "/photo/DCIM", &top) && !dm_fat_lookup(v, "/DCIM", &top)) || !(top.attr & DM_ATTR_DIR))
        return v->io_errors ? -1 : 0; // no photo was ever taken
    dm_fat_dir *folders = malloc(sizeof(*folders)), *files = malloc(sizeof(*files));
    int n = -1, more = 1;
    if (folders && files && dm_fat_opendir(v, top.cluster, folders))
    {
        dm_fat_dirent folder, photo;
        n = 0;
        while (more == 1 && (more = dm_fat_readdir(folders, &folder)) == 1)
        {
            if (!(folder.attr & DM_ATTR_DIR) || folder.name[0] == '.' || !dm_fat_opendir(v, folder.cluster, files))
                continue;
            while (more == 1 && dm_fat_readdir(files, &photo) == 1)
                if (is_photo(&photo))
                {
                    n++;
                    if (fn && !fn(ctx, plain(folder.short_name, strlen(folder.short_name)) ? folder.short_name : "other",
                                  &photo))
                        more = 0;
                }
        }
        if (more < 0 && !n)
            n = -1;
    }
    free(folders);
    free(files);
    return n;
}

void dm_photo_name(char *out, size_t len, const char *name, int number, int again)
{
    size_t l = strlen(name);
    bool own = l > 4 && l < 32 && plain(name, l - 4) && name[l - 4] == '.' && plain(name + l - 3, 3);
    char base[32];
    if (own)
        snprintf(base, sizeof(base), "%.*s", (int)(l - 4), name);
    else
        snprintf(base, sizeof(base), "photo_%d", number);
    const char *end = own ? name + l - 4 : ".jpg";
    if (again)
        snprintf(out, len, "%s_%d%s", base, again, end);
    else
        snprintf(out, len, "%s%s", base, end);
}
