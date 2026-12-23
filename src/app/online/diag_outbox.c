// DS Medic - reports that wait on the card until they can be sent
// (DSMedic/outbox), and the log of what was sent (DSMedic/diag_log.txt).
// SPDX-License-Identifier: MIT
#include "diag_parts.h"

#include <dirent.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

static void stamp(char *out, size_t len)
{
    int64_t t = plat_unix_time();
    if (t <= 0)
    {
        dm_strlcpy(out, "(clock not set)", len);
        return;
    }
    int y, mo, d, hh, mi, ss;
    dm_civil_from_unix(t, &y, &mo, &d, &hh, &mi, &ss);
    snprintf(out, len, "%04d-%02d-%02d %02d:%02d", y, mo, d, hh, mi);
}

void diag_log(const char *fmt, ...)
{
    char msg[160], path[DM_PATH_MAX], when[24];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(msg, sizeof(msg), fmt, ap);
    va_end(ap);
    if (!repair_path("diag_log.txt", path, sizeof(path)))
        return;
    FILE *f = fopen(path, "ab");
    if (!f)
        return;
    stamp(when, sizeof(when));
    fprintf(f, "%s  %s\r\n", when, msg);
    fclose(f);
}

// ---------------------------------------------------------------------------
// reports waiting on the card (DSMedic/outbox/report_NNNNN.json)

static bool outbox_dir(char *out, size_t len)
{
    if (!repair_path("outbox", out, len))
        return false;
    mkdir(out, 0777);
    return true;
}

static int ob_cmp(const void *a, const void *b)
{
    return strcmp(((const ob_name *)a)->name, ((const ob_name *)b)->name);
}

// Oldest first.
int outbox_list(ob_name *out, int max)
{
    char dir[DM_PATH_MAX];
    if (!outbox_dir(dir, sizeof(dir)))
        return 0;
    DIR *d = opendir(dir);
    if (!d)
        return 0;
    int n = 0;
    struct dirent *e;
    while ((e = readdir(d)) != NULL && n < max)
    {
        size_t l = strlen(e->d_name);
        if (l < 12 || l >= sizeof(out[0].name) || strncmp(e->d_name, "report_", 7) != 0 ||
            strcmp(e->d_name + l - 5, ".json") != 0)
            continue;
        dm_strlcpy(out[n++].name, e->d_name, sizeof(out[0].name));
    }
    closedir(d);
    qsort(out, (size_t)n, sizeof(out[0]), ob_cmp);
    return n;
}

bool outbox_path(const char *name, char *out, size_t len)
{
    char dir[DM_PATH_MAX];
    if (!outbox_dir(dir, sizeof(dir)))
        return false;
    snprintf(out, len, "%s/%s", dir, name);
    return true;
}

int outbox_count(void)
{
    ob_name l[32];
    return outbox_list(l, 32);
}

// Deletes every waiting report. Returns how many there were.
int outbox_clear(void)
{
    ob_name l[32];
    int n = outbox_list(l, 32), gone = 0;
    for (int i = 0; i < n; i++)
    {
        char p[DM_PATH_MAX];
        if (outbox_path(l[i].name, p, sizeof(p)) && remove(p) == 0)
            gone++;
    }
    return gone;
}

bool outbox_add(const char *json, size_t n, char *name, size_t namelen)
{
    ob_name l[32];
    int have = outbox_list(l, 32);
    for (int i = 0; i + DIAG_WAITING_MAX <= have; i++) // keep the newest
    {
        char p[DM_PATH_MAX];
        if (outbox_path(l[i].name, p, sizeof(p)))
            remove(p);
    }
    A.set.reports++;
    snprintf(name, namelen, "report_%05lu.json", (unsigned long)(A.set.reports % 100000));
    char p[DM_PATH_MAX];
    if (!outbox_path(name, p, sizeof(p)) || !app_write_file(p, json, n))
    {
        app_error("Report could not be saved on the card");
        name[0] = 0;
        return false;
    }
    app_settings_save();
    return true;
}
