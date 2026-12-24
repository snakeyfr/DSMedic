// DS Medic - the files on the card, for the checks in src/core.
//
// src/core has no file system of its own: it asks for files through a dm_vfs
// (src/core/console/carts.h). This one is the card that DS Medic runs from. It only
// reads.
// SPDX-License-Identifier: MIT
#include "app.h"

#include <dirent.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>

static struct
{
    DIR *dir; // the folder that is being listed, and how far
    char path[DM_PATH_MAX];
    int idx;
} L;

// "/DSMedic" -> "sd:/DSMedic"
static void full_path(const char *p, char *out, size_t len)
{
    size_t bl = strlen(plat_root());
    if (bl && plat_root()[bl - 1] == '/')
        bl--;
    snprintf(out, len, "%.*s%s", (int)bl, plat_root(), p);
}

static bool look(const char *full, uint32_t *size, bool *is_dir)
{
    struct stat st;
    if (stat(full, &st) != 0)
        return false;
    *size = (uint32_t)st.st_size;
    *is_dir = S_ISDIR(st.st_mode);
    return true;
}

static bool card_stat(void *ctx, const char *path, uint32_t *size, bool *is_dir)
{
    (void)ctx;
    char full[DM_PATH_MAX];
    full_path(path, full, sizeof(full));
    return look(full, size, is_dir);
}

static int32_t card_read(void *ctx, const char *path, uint32_t off, void *buf, uint32_t len)
{
    (void)ctx;
    char full[DM_PATH_MAX];
    full_path(path, full, sizeof(full));
    FILE *f = fopen(full, "rb");
    if (!f)
        return -1;
    int32_t n = -1;
    if (fseek(f, (long)off, SEEK_SET) == 0)
        n = (int32_t)fread(buf, 1, len, f);
    fclose(f);
    return n;
}

static struct dirent *next_entry(void)
{
    struct dirent *e;
    do
        e = readdir(L.dir);
    while (e && (strcmp(e->d_name, ".") == 0 || strcmp(e->d_name, "..") == 0));
    if (e)
        L.idx++;
    return e;
}

static bool card_list(void *ctx, const char *dir, int idx, char *name, size_t namelen, uint32_t *size, bool *is_dir)
{
    (void)ctx;
    char full[DM_PATH_MAX], path[2 * DM_PATH_MAX];
    full_path(dir, full, sizeof(full));
    if (!L.dir || strcmp(full, L.path) != 0 || idx != L.idx)
    {
        card_files_close();
        L.dir = opendir(full);
        dm_strlcpy(L.path, full, sizeof(L.path));
        L.idx = 0;
        while (L.dir && L.idx < idx)
            if (!next_entry())
                return false;
    }
    struct dirent *e = L.dir ? next_entry() : NULL;
    if (!e)
        return false;
    dm_strlcpy(name, e->d_name, namelen);
    snprintf(path, sizeof(path), "%s%s%s", full, full[strlen(full) - 1] == '/' ? "" : "/", e->d_name);
    if (!look(path, size, is_dir))
    {
        *size = 0;
        *is_dir = false;
    }
    return true;
}

static bool card_hidden(void *ctx, const char *path)
{
    (void)ctx;
    char full[DM_PATH_MAX];
    full_path(path, full, sizeof(full));
    return plat_file_hidden(full);
}

const dm_vfs *card_files(void)
{
    static const dm_vfs k_card = { card_stat, card_read, card_list, NULL, card_hidden };
    return plat_root()[0] ? &k_card : NULL;
}

void card_files_close(void)
{
    if (L.dir)
        closedir(L.dir);
    L.dir = NULL;
}

bool app_entry_is_dir(const char *full, const struct dirent *e)
{
#ifdef DT_DIR
    if (e->d_type == DT_DIR)
        return true;
    if (e->d_type != DT_UNKNOWN)
        return false;
#endif
    struct stat st;
    return stat(full, &st) == 0 && S_ISDIR(st.st_mode);
}
