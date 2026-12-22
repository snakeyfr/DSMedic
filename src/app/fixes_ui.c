// DS Medic - the fixes list behind the Repair Mode tips: the copy built into
// the app, the downloaded copy on the card (DSMedic/fixes.txt) and
// "Check online for fixes".
// SPDX-License-Identifier: MIT
#include "app.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define FIXES_DL_MAX (64 * 1024)

static dm_fixes g_fx;
static bool g_loaded;
static int g_online_n;         // fixes from DSMedic/fixes.txt
static char g_online_date[16]; // its "updated" date

// The "updated" date of a list, without parsing it all.
static void list_date(const char *text, char *out, size_t len)
{
    out[0] = 0;
    const char *p = strstr(text, "\nupdated");
    if (!p)
        return;
    p = strchr(p, '=');
    if (!p)
        return;
    p++;
    while (*p == ' ' || *p == '\t')
        p++;
    size_t n = 0;
    while (p[n] && p[n] != '\r' && p[n] != '\n' && n + 1 < len)
    {
        out[n] = p[n] >= 0x20 && p[n] < 0x7F ? p[n] : '?';
        n++;
    }
    while (n > 0 && out[n - 1] == ' ')
        n--;
    out[n] = 0;
}

static void load(const char *online, size_t n)
{
    memset(&g_fx, 0, sizeof(g_fx));
    g_online_n = 0;
    g_online_date[0] = 0;
    // the downloaded list first, so its tips win over the built-in ones
    if (online && n)
    {
        g_online_n = dm_fixes_parse(&g_fx, online, n);
        if (g_online_n)
            list_date(online, g_online_date, sizeof(g_online_date));
    }
    dm_fixes_parse(&g_fx, dm_fixes_builtin, dm_fixes_builtin_len);
    g_loaded = true;
}

static void fixes_load(void)
{
    if (g_loaded)
        return;
    char path[DM_PATH_MAX];
    char *buf = NULL;
    size_t n = 0;
    FILE *f = repair_path("fixes.txt", path, sizeof(path)) ? fopen(path, "rb") : NULL;
    if (f)
    {
        buf = malloc(FIXES_DL_MAX);
        if (buf)
        {
            n = fread(buf, 1, FIXES_DL_MAX - 1, f);
            buf[n] = 0;
        }
        fclose(f);
    }
    load(buf, n);
    free(buf);
}

const dm_fix *fixes_for(int sec, dm_status st, const char *line)
{
    fixes_load();
    return dm_fixes_find(&g_fx, sec >= 0 && sec < SEC_COUNT ? A.sec[sec].id : NULL, st, line);
}

void fixes_describe(char *out, size_t len)
{
    fixes_load();
    char built[16];
    list_date(dm_fixes_builtin, built, sizeof(built));
    if (g_online_n)
        snprintf(out, len, "In use: the downloaded list (%d tip%s%s%s) and the built-in list (%s).", g_online_n,
                 g_online_n == 1 ? "" : "s", g_online_date[0] ? ", updated " : "", g_online_date, built);
    else
        snprintf(out, len, "In use: the built-in list (%d tips, updated %s).", g_fx.n, built);
}

static bool save_list(const char *body, size_t n)
{
    char path[DM_PATH_MAX], tmp[DM_PATH_MAX];
    if (!repair_path("fixes.txt", path, sizeof(path)) || !repair_path("fixes.tmp", tmp, sizeof(tmp)))
        return false;
    FILE *f = fopen(tmp, "wb");
    if (!f)
        return false;
    bool ok = fwrite(body, 1, n, f) == n;
    if (fclose(f) != 0)
        ok = false;
    if (!ok)
    {
        remove(tmp);
        return false;
    }
    remove(path);
    return rename(tmp, path) == 0;
}

// Top screen behind the messages: which lists the tips use.
static void top_fixes(void)
{
    top_header();
    ui_text_center(SCR_TOP, &font_bold, SCR_W / 2, 66, C_ACC_L, "Online fixes");
    char d[160], lines[6][64];
    fixes_describe(d, sizeof(d));
    int n = ui_wrap(d, 38, lines, 6);
    for (int i = 0; i < n; i++)
        ui_text_center(SCR_TOP, &font_small, SCR_W / 2, 88 + i * 11, C_TEXT, lines[i]);
}

bool fixes_online(void)
{
    char t[400], why[200];
    app_server_info s;
    if (!app_server(&s, why, sizeof(why)))
    {
        snprintf(t, sizeof(t), "%s\n\nThere is nothing to check online. The tips use the fixes list built into the app.",
                 why);
        top_fixes();
        msg_box("Online fixes", t);
        return false;
    }

    char *body = NULL;
    size_t blen = 0;
    int st = 0;
    work_begin_net("Online fixes", "Starting Wi-Fi...");
    int cr = app_wifi_connect(why, sizeof(why));
    if (cr == 0)
    {
        work_tick(-1, "Downloading the fixes list...");
        body = app_server_call("get fixes.txt", NULL, 0, FIXES_DL_MAX, &blen, &st, why, sizeof(why));
        if (st == 200)
            update_tell_late();
    }
    else if (cr == -2)
        dm_strlcpy(why, "Cancelled", sizeof(why));
    plat_net_disconnect();
    work_end();

    int n = 0;
    if (st == 200)
    {
        // check it is a fixes list before it replaces anything
        dm_fixes *tmp = malloc(sizeof(dm_fixes));
        if (tmp)
        {
            memset(tmp, 0, sizeof(*tmp));
            n = dm_fixes_parse(tmp, body, blen);
            free(tmp);
        }
        if (!n)
            dm_strlcpy(why, "The server's answer is not a fixes list", sizeof(why));
    }
    if (!n)
    {
        free(body);
        top_fixes();
        if (!strcmp(why, "Cancelled"))
        {
            msg_box("Cancelled", "Nothing was downloaded. The tips use the list they had.");
            return false;
        }
        snprintf(t, sizeof(t), "%s.\n\nThe tips use the list they had.", why);
        app_error("Online fixes: %s", why);
        msg_box("Not updated", t);
        return false;
    }

    bool saved = save_list(body, blen);
    if (saved)
    {
        g_loaded = false;
        fixes_load();
    }
    else
        load(body, blen); // for this session at least
    free(body);
    char date[40] = "";
    if (g_online_date[0])
        snprintf(date, sizeof(date), " (list updated %s)", g_online_date);
    snprintf(t, sizeof(t), "Downloaded %d tip%s%s. Repair Mode's tips now use them.\n\n%s", g_online_n,
             g_online_n == 1 ? "" : "s", date,
             saved ? "A copy is kept in DSMedic/fixes.txt for next time."
                   : "The list could not be saved on the card, so it is only used until DS Medic closes.");
    top_fixes();
    msg_box("Fixes list updated", t);
    return true;
}
