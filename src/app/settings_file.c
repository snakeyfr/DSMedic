// DS Medic - DSMedic/settings.ini: what the user chose, kept on the card. What
// it may hold is in src/core/common/settings.h.
// SPDX-License-Identifier: MIT
#include "app.h"

#include <stdio.h>
#include <string.h>

#include "update.h"

bool app_read_text(const char *path, char *buf, size_t len)
{
    FILE *f = fopen(path, "rb");
    if (!f)
        return false;
    size_t n = fread(buf, 1, len - 1, f);
    fclose(f);
    buf[n] = 0;
    return true;
}

bool app_write_file(const char *path, const void *data, size_t n)
{
    FILE *f = fopen(path, "wb");
    if (!f)
        return false;
    bool ok = fwrite(data, 1, n, f) == n;
    if (fclose(f) != 0)
        ok = false;
    if (!ok)
        remove(path);
    return ok;
}

void app_settings_load(void)
{
    dm_settings_defaults(&A.set);
    char path[DM_PATH_MAX], tmp[DM_PATH_MAX];
    static char buf[2048];
    if (!repair_path("settings.ini", path, sizeof(path)) || !repair_path("settings.tmp", tmp, sizeof(tmp)))
        return;
    // settings.tmp is the new copy of an interrupted save
    if (app_read_text(path, buf, sizeof(buf)) || app_read_text(tmp, buf, sizeof(buf)))
        dm_settings_parse(&A.set, buf);
    // Who still has the look that everybody started with gets the new one, once. It was "console" up to 1.4.0.1 and
    // "mint" up to 1.5.
    const char *before = dm_version_cmp(A.set.last_version, "1.4.0.2") < 0 ? "console" : "mint";
    if (dm_version_cmp(A.set.last_version, "2.0") < 0 && !strcmp(A.set.theme, before))
    {
        dm_settings fresh;
        dm_settings_defaults(&fresh);
        dm_strlcpy(A.set.theme, fresh.theme, sizeof(A.set.theme));
    }
}

bool app_settings_save(void)
{
    if (!A.set.have_secret)
    {
        app_random(A.set.secret, sizeof(A.set.secret));
        A.set.have_secret = true;
    }
    char path[DM_PATH_MAX], tmp[DM_PATH_MAX], buf[1400]; // the longest server address leaves room to spare
    if (!repair_path("settings.ini", path, sizeof(path)) || !repair_path("settings.tmp", tmp, sizeof(tmp)))
        return false;
    size_t n = dm_settings_format(&A.set, buf, sizeof(buf));
    if (!n || !app_write_file(tmp, buf, n))
    {
        app_error("Settings could not be saved");
        return false;
    }
    remove(path);
    if (rename(tmp, path) != 0)
    {
        app_error("Settings could not be saved (rename)");
        return false;
    }
    return true;
}
