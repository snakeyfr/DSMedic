// DS Medic - File Check (an unlocked feature): picks a file on the card, and
// shows its size and checksums and whether it is damaged. It only reads.
// SPDX-License-Identifier: MIT
#include "app.h"

#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>

#include "filecheck.h"

#define ENTRIES 600
#define NAMES 32768
#define SEEN 8 // files checked before that are remembered

typedef struct
{
    uint16_t name; // where it starts in names
    bool dir;
} entry;

static struct
{
    char dir[DM_PATH_MAX]; // the open folder, "" = the card itself, "/roms/nds"
    char names[NAMES];
    entry e[ENTRIES];
    int n;
    bool more; // there are more entries than are shown
    menu_item items[ENTRIES];
    char labels[ENTRIES][40];
} *g;

static struct
{
    char path[64];
    uint8_t sha256[32];
} g_seen[SEEN];
static int g_nseen;

static const char *root(char *out, size_t len)
{
    dm_strlcpy(out, plat_root(), len);
    size_t n = strlen(out);
    if (n && out[n - 1] == '/')
        out[n - 1] = 0;
    return out;
}

static int by_name(const void *a, const void *b)
{
    const entry *x = a, *y = b;
    if (x->dir != y->dir)
        return x->dir ? -1 : 1;
    return strcasecmp(g->names + x->name, g->names + y->name);
}

// A name as the font can show it, cut in the middle: the ending matters.
static void show_name(const char *name, char *out, size_t len)
{
    char t[256];
    size_t n = 0;
    for (const unsigned char *p = (const unsigned char *)name; *p && n + 1 < sizeof(t); p++)
        if (*p < 0x80 || *p >= 0xC0) // one mark for a character of several bytes
            t[n++] = *p >= 0x20 && *p < 0x7F ? (char)*p : '?';
    t[n] = 0;
    if (n < len)
        dm_strlcpy(out, t, len);
    else
        snprintf(out, len, "%.*s...%s", (int)(len - 1 - 3 - 12), t, t + n - 12);
}

// False: the folder cannot be read.
static bool read_dir(void)
{
    char base[DM_PATH_MAX], full[DM_PATH_MAX * 2 + 260];
    root(base, sizeof(base));
    snprintf(full, sizeof(full), "%s%s/", base, g->dir);
    g->n = 0;
    g->more = false;
    DIR *d = opendir(full);
    if (!d)
        return false;
    size_t used = 0;
    struct dirent *e;
    while ((e = readdir(d)) != NULL)
    {
        size_t n = strlen(e->d_name) + 1;
        if (e->d_name[0] == '.')
            continue; // ".", ".." and hidden files
        if (g->n == ENTRIES || used + n > NAMES)
        {
            g->more = true;
            break;
        }
        snprintf(full, sizeof(full), "%s%s/%s", base, g->dir, e->d_name);
        memcpy(g->names + used, e->d_name, n);
        g->e[g->n++] = (entry){ (uint16_t)used, app_entry_is_dir(full, e) };
        used += n;
    }
    closedir(d);
    qsort(g->e, (size_t)g->n, sizeof(g->e[0]), by_name);
    for (int i = 0; i < g->n; i++)
    {
        size_t len = sizeof(g->labels[i]) - 2;
        show_name(g->names + g->e[i].name, g->labels[i], len);
        if (g->e[i].dir)
            strcat(g->labels[i], "/");
        g->items[i] = (menu_item){ g->labels[i], NULL, -1, false, NULL };
    }
    return true;
}

static void draw_top(int idx)
{
    top_header();
    ui_round_rect(SCR_TOP, 6, 60, SCR_W - 12, 128, C_PANEL);
    ui_text(SCR_TOP, &font_bold, 14, 64, C_ACC_L, "File Check");
    char t[300], lines[4][64];
    snprintf(t, sizeof(t), "%s", g->dir[0] ? g->dir : "/");
    show_name(t, lines[0], 34);
    ui_textf(SCR_TOP, &font_small, 14, 80, C_DIM, "In %s", lines[0]);
    if (idx < g->n)
    {
        show_name(g->names + g->e[idx].name, t, 148);
        int n = ui_wrap(t, 38, lines, 4);
        for (int i = 0; i < n; i++)
            ui_text(SCR_TOP, &font_small, 14, 96 + i * 11, C_TEXT, lines[i]);
        ui_text(SCR_TOP, &font_small, 14, 146, C_ACC_L,
                g->e[idx].dir ? "A: open this folder" : "A: check this file");
    }
    ui_text(SCR_TOP, &font_small, 14, 158, C_DIM, g->dir[0] ? "B: one folder up" : "B: back to All Tests");
    if (g->more)
        ui_textf(SCR_TOP, &font_small, 14, 173, C_WARN, "Only %d entries are shown", ENTRIES);
}

// ---------------------------------------------------------------------------
// one file

static dm_filesum g_sum;
static const char *g_sum_name;

static const char *qr_label(void)
{
    return "Y: Show it as a QR code";
}
static const char *qr_short(void)
{
    return "QR";
}
static bool qr_open(int idx)
{
    (void)idx;
    char t[500];
    if (dm_filesum_text(&g_sum, g_sum_name, t, sizeof(t)))
        qr_screen("File Check", t,
                  "Point your phone's camera at the top screen. It reads the size and the checksums of the file, to "
                  "compare or search for them there.",
                  "");
    return true;
}

// Reads the whole file. False: cancelled, or it could not be read (why).
static bool sum_file(const char *full, const char *shown, char *why, size_t wl)
{
    FILE *f = fopen(full, "rb");
    uint8_t *buf = malloc(32768);
    why[0] = 0;
    bool ok = f && buf;
    if (!ok)
        snprintf(why, wl, f ? "Not enough memory" : "The file could not be opened");
    else
    {
        fseek(f, 0, SEEK_END);
        long size = ftell(f);
        fseek(f, 0, SEEK_SET);
        dm_filesum_init(&g_sum);
        work_begin("File Check", shown);
        size_t n;
        while (ok && (n = fread(buf, 1, 32768, f)) > 0)
        {
            dm_filesum_add(&g_sum, buf, n);
            ok = work_tick(size > 0 ? (int)((uint64_t)g_sum.size * 100 / (uint64_t)size) : 0, NULL);
        }
        if (ok && (ferror(f) || (size >= 0 && g_sum.size != (uint32_t)size)))
        {
            snprintf(why, wl, "The card gave no more data after %lu bytes. Run the storage check",
                     (unsigned long)g_sum.size);
            ok = false;
        }
        work_end();
    }
    free(buf);
    if (f)
        fclose(f);
    if (ok)
        dm_filesum_end(&g_sum);
    return ok;
}

static void check_file(const char *name)
{
    char full[DM_PATH_MAX * 2 + 260], shown[64], path[64], why[120], t[200];
    root(full, sizeof(full));
    size_t n = strlen(full);
    snprintf(full + n, sizeof(full) - n, "%s/%s", g->dir, name);
    show_name(name, shown, sizeof(shown));
    show_name(full + n, path, sizeof(path)); // "/roms/game.nds"
    if (!sum_file(full, shown, why, sizeof(why)))
    {
        snprintf(t, sizeof(t), "%s.\n\n%s", why, shown);
        if (why[0])
            msg_box("Not checked", t);
        return;
    }
    int same = -1;
    for (int i = 0; i < DM_MIN(g_nseen, SEEN); i++)
        if (!memcmp(g_seen[i].sha256, g_sum.sha256, 32))
            same = i;
    dm_section s;
    sec_init(&s, "file", "File Check", 0);
    sec_unscored(&s);
    dm_filesum_report(&g_sum, shown, same >= 0 && strcmp(g_seen[same].path, path) != 0 ? g_seen[same].path : NULL, &s);
    sec_finish(&s);
    if (same < 0)
    {
        int i = g_nseen++ % SEEN; // the oldest one goes
        dm_strlcpy(g_seen[i].path, path, sizeof(g_seen[i].path));
        memcpy(g_seen[i].sha256, g_sum.sha256, 32);
    }
    static const view_opts k_qr = { qr_label, qr_short, qr_open };
    dm_section *list[1] = { &s };
    g_sum_name = shown;
    view_sections_opts(list, 1, 0, NULL, &k_qr);
    sec_free(&s);
}

void file_check(void)
{
    if (!plat_root()[0])
    {
        msg_box("File Check", "No card was found that DS Medic can read files from.");
        return;
    }
    g = calloc(1, sizeof(*g));
    if (!g)
    {
        msg_box("File Check", "Not enough memory.");
        return;
    }
    char from[256] = ""; // the folder that was left: the cursor goes back to it
    bool ok = read_dir();
    for (;;)
    {
        int sel = 0, c = -1;
        for (int i = 0; from[0] && i < g->n; i++)
            if (!strcmp(g->names + g->e[i].name, from))
                sel = i;
        from[0] = 0;
        if (!ok)
            msg_box("File Check", "This folder could not be read. Run the storage check to see whether the card has a "
                                  "problem.");
        else if (!g->n)
            msg_box("File Check", "There is nothing in this folder.");
        else
            while ((c = menu_pick("File Check", g->items, g->n, &sel, draw_top)) >= 0 && !g->e[c].dir)
                check_file(g->names + g->e[c].name);
        size_t n = strlen(g->dir);
        if (c >= 0)
        {
            const char *name = g->names + g->e[c].name;
            if (n + 1 + strlen(name) < sizeof(g->dir))
                snprintf(g->dir + n, sizeof(g->dir) - n, "/%s", name);
            else
                msg_box("File Check", "The path of this folder is too long.");
        }
        else if (n)
        {
            char *slash = strrchr(g->dir, '/');
            dm_strlcpy(from, slash + 1, sizeof(from));
            *slash = 0;
        }
        else
            break;
        ok = read_dir();
    }
    free(g);
    g = NULL;
}
