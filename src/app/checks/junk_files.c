// DS Medic - files that a Mac leaves on every card it copies to (._name and
// .DS_Store). The card check looks for them, and Repair Mode moves them to
// DSMedic/Junk.
// SPDX-License-Identifier: MIT
#include "app.h"

#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#define JUNK_MAX 256
#define JUNK_ENTRIES 4000
#define JUNK_DIRS 400
#define JUNK_DEPTH 8

static char (*g_junk)[DM_PATH_MAX]; // paths from the root ("/._game.nds")
static int g_njunk;

static void root_base(char *out, size_t len)
{
    dm_strlcpy(out, plat_root(), len);
    size_t l = strlen(out);
    if (l && out[l - 1] == '/')
        out[l - 1] = 0;
}

void junk_scan(dm_section *s, uint32_t cluster_bytes)
{
    memset(&A.junk, 0, sizeof(A.junk));
    g_njunk = 0;
    if (!plat_root()[0])
        return;
    if (!g_junk)
        g_junk = malloc(sizeof(*g_junk) * JUNK_MAX);
    char (*dirs)[DM_PATH_MAX] = malloc(sizeof(*dirs) * JUNK_DIRS);
    uint8_t *depth = malloc(JUNK_DIRS);
    if (!g_junk || !dirs || !depth)
    {
        free(dirs);
        free(depth);
        return;
    }
    char base[DM_PATH_MAX];
    root_base(base, sizeof(base));
    int ndirs = 1, next = 0;
    dm_strlcpy(dirs[0], "/", DM_PATH_MAX);
    depth[0] = 0;
    work_begin("Storage Check", "Looking for files from a Mac...");
    dm_junkscan *j = &A.junk;
    while (next < ndirs && !j->truncated)
    {
        char rel[DM_PATH_MAX], full[DM_PATH_MAX + 8];
        dm_strlcpy(rel, dirs[next], sizeof(rel));
        int d = depth[next++];
        snprintf(full, sizeof(full), "%s%s", base, rel);
        DIR *dir = opendir(full);
        if (!dir)
            continue;
        struct dirent *e;
        while ((e = readdir(dir)) != NULL)
        {
            if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, ".."))
                continue;
            if (++j->scanned > JUNK_ENTRIES)
            {
                j->scanned--;
                j->truncated = true;
                break;
            }
            if (!work_tick(-1, NULL))
            {
                j->truncated = true;
                break;
            }
            char erel[DM_PATH_MAX], efull[DM_PATH_MAX + 8];
            int n = snprintf(erel, sizeof(erel), "%s%s%s", rel, d ? "/" : "", e->d_name);
            if (n < 0 || n >= (int)sizeof(erel))
                continue;
            snprintf(efull, sizeof(efull), "%s%s", base, erel);
            bool is_dir = app_entry_is_dir(efull, e);
            dm_junk kind = DM_JUNK_NONE;
            uint32_t size = 0;
            if (is_dir)
                kind = dm_junk_kind(e->d_name, true, d == 0, NULL, 0);
            else if (e->d_name[0] == '.')
            {
                uint8_t head[8];
                size_t got = 0;
                FILE *f = fopen(efull, "rb");
                if (f)
                {
                    got = fread(head, 1, sizeof(head), f);
                    fseek(f, 0, SEEK_END);
                    long sz = ftell(f);
                    size = sz > 0 ? (uint32_t)sz : 0;
                    fclose(f);
                }
                kind = dm_junk_kind(e->d_name, false, d == 0, head, got);
            }
            if (kind != DM_JUNK_NONE)
            {
                if (kind == DM_JUNK_MACDIR)
                    j->dirs++;
                else
                {
                    j->files++;
                    j->bytes += size;
                    j->clusters += cluster_bytes ? DM_MAX(1u, (size + cluster_bytes - 1) / cluster_bytes) : 1;
                }
                if (g_njunk < JUNK_MAX)
                    dm_strlcpy(g_junk[g_njunk++], erel, DM_PATH_MAX);
                continue;
            }
            // folders to look into: not DS Medic's own Junk folder
            if (is_dir && d + 1 < JUNK_DEPTH && ndirs < JUNK_DIRS && strcmp(erel, "/DSMedic/Junk") != 0)
            {
                dm_strlcpy(dirs[ndirs], erel, DM_PATH_MAX);
                depth[ndirs++] = (uint8_t)(d + 1);
            }
        }
        closedir(dir);
    }
    work_end();
    free(dirs);
    free(depth);
    j->ran = true;
    dm_junk_report(j, cluster_bytes, s);
}

int junk_count(void)
{
    return A.junk.ran ? g_njunk : 0;
}

int junk_move(int *failed, char *where, size_t wlen)
{
    *failed = 0;
    char dir[DM_PATH_MAX], base[DM_PATH_MAX];
    if (!repair_path("Junk", dir, sizeof(dir)))
        return -1;
    mkdir(dir, 0777);
    struct stat st;
    if (stat(dir, &st) != 0 || !S_ISDIR(st.st_mode))
        return -1;
    dm_strlcpy(where, dir, wlen);
    root_base(base, sizeof(base));
    char lp[DM_PATH_MAX + 16];
    snprintf(lp, sizeof(lp), "%s/list.txt", dir);
    FILE *list = fopen(lp, "a");
    if (!list)
        return -1;
    fprintf(list, "# Moved by DS Medic %s. To put a file back, move it to the path on its left and remove the "
                  "number in front of its name.\n",
            DM_VERSION_FULL);
    int moved = 0, num = 1;
    for (int i = 0; i < g_njunk; i++)
    {
        const char *rel = g_junk[i];
        const char *name = strrchr(rel, '/');
        name = name ? name + 1 : rel;
        char src[DM_PATH_MAX + 8], dst[DM_PATH_MAX + 64];
        snprintf(src, sizeof(src), "%s%s", base, rel);
        // the next free number
        do
            snprintf(dst, sizeof(dst), "%s/%04d_%s", dir, num++, name);
        while (stat(dst, &st) == 0 && num < 10000);
        if (rename(src, dst) == 0)
        {
            fprintf(list, "%s -> %s\n", rel, strrchr(dst, '/') + 1);
            moved++;
        }
        else
            (*failed)++;
    }
    fclose(list);
    g_njunk = 0;
    return moved;
}
