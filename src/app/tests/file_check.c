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
#include "lang.h"

static const char k_title[] = "File Check";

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
    return true;
}

// ---------------------------------------------------------------------------
// the folder

static void top_draw(int i)
{
    enum { X = 16, W = SCR_W - 2 * X };
    char t[300], shown[148], lines[4][UI_LINE];
    top_page(k_title);
    ui_card(SCR_TOP, 6, 24, SCR_W - 12, 163);
    show_name(g->dir[0] ? g->dir : "/", shown, 60);
    ui_icon(SCR_TOP, ICO_FOLDER, UI_NORMAL, X, 30, C_ACC_L);
    ui_text_fit_raw(SCR_TOP, &font_bold, X + 22, 31, W - 22, C_ACC_L, shown);
    ui_hline(SCR_TOP, X, 51, W, C_LINE);
    show_name(g->names + g->e[i].name, shown, sizeof(shown));
    const int n = ui_wrap_raw(&font_text, shown, W, lines, 4);
    for (int k = 0; k < n; k++)
        ui_text_raw(SCR_TOP, &font_text, X, 58 + k * font_text.step, C_TEXT, lines[k]);
    ui_text(SCR_TOP, &font_small, X, 124, C_DIM, g->e[i].dir ? "A: open this folder" : "A: check this file");
    if (g->more)
    {
        phrase(t, sizeof(t), "Only %d entries are shown", ENTRIES);
        ui_text(SCR_TOP, &font_small, X, 168, C_WARN, t);
    }
}

static void entry_row(void *ctx, int i, list_row *r)
{
    static char name[56];
    (void)ctx;
    show_name(g->names + g->e[i].name, name, sizeof(name));
    r->raw = true;
    r->label = name;
    r->icon = g->e[i].dir ? ICO_FOLDER : ICO_FILE;
}

// Lets the user choose an entry. LIST_NONE: one folder up.
static int choose(int sel)
{
    static const page_button k_up[] = { { K_B, "One folder up", false } }, k_back[] = { BACK_BUTTON };
    const page_button *button = g->dir[0] ? k_up : k_back;
    ui_list list;
    bot_page();
    buttons_draw(button, 1);
    list_open(&list, g->n, entry_row, NULL, 0, FOOT_Y - 2, sel);
    list_draw(&list);
    top_draw(list.sel);
    plat_snapshot(k_title);
    wait_release();
    while (!plat_quit_requested())
    {
        top_refresh();
        plat_frame();
        if (buttons_input(button, 1))
            break;
        const int before = list.sel, i = list_input(&list);
        list_draw(&list);
        if (list.sel != before)
            top_draw(list.sel);
        if (i != LIST_NONE)
            return i;
    }
    return LIST_NONE;
}

// ---------------------------------------------------------------------------
// one file

static dm_filesum g_sum;
static const char *g_sum_name;

static const char *qr_label(void)
{
    return "QR code";
}

static bool qr_open(int page)
{
    (void)page;
    char t[500];
    if (dm_filesum_text(&g_sum, g_sum_name, t, sizeof(t)))
        qr_screen(k_title, t,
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
        phrase(why, wl, f ? "Not enough memory" : "The file could not be opened");
    else
    {
        fseek(f, 0, SEEK_END);
        long size = ftell(f);
        fseek(f, 0, SEEK_SET);
        dm_filesum_init(&g_sum);
        work_begin(k_title, shown);
        size_t n;
        while (ok && (n = fread(buf, 1, 32768, f)) > 0)
        {
            dm_filesum_add(&g_sum, buf, n);
            ok = work_tick(size > 0 ? (int)((uint64_t)g_sum.size * 100 / (uint64_t)size) : 0, NULL);
        }
        if (ok && (ferror(f) || (size >= 0 && g_sum.size != (uint32_t)size)))
        {
            phrase(why, wl, "The card gave no more data after %lu bytes. Run the storage check",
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
        phrase(t, sizeof(t), "%s.\n\n%s", why, shown);
        if (why[0])
            msg_box("Not checked", t);
        return;
    }
    int same = -1;
    for (int i = 0; i < DM_MIN(g_nseen, SEEN); i++)
        if (!memcmp(g_seen[i].sha256, g_sum.sha256, 32))
            same = i;
    dm_section s;
    sec_init(&s, "file", k_title);
    dm_filesum_report(&g_sum, shown, same >= 0 && strcmp(g_seen[same].path, path) != 0 ? g_seen[same].path : NULL, &s);
    sec_finish(&s);
    if (same < 0)
    {
        int i = g_nseen++ % SEEN; // the oldest one goes
        dm_strlcpy(g_seen[i].path, path, sizeof(g_seen[i].path));
        memcpy(g_seen[i].sha256, g_sum.sha256, 32);
    }
    static const view_extra k_qr = { qr_label, qr_open };
    dm_section *list[1] = { &s };
    g_sum_name = shown;
    view_sections_ex(list, 1, 0, NULL, &k_qr);
    sec_free(&s);
}

// Where a folder is in the list, 0 when it is not there.
static int entry_named(const char *name)
{
    for (int i = 0; name[0] && i < g->n; i++)
        if (!strcmp(g->names + g->e[i].name, name))
            return i;
    return 0;
}

static void folder_open(const char *name)
{
    const size_t n = strlen(g->dir);
    if (n + 1 + strlen(name) < sizeof(g->dir))
        snprintf(g->dir + n, sizeof(g->dir) - n, "/%s", name);
    else
        msg_box(k_title, "The path of this folder is too long.");
}

// Lets the user look around in the open folder. Returns the folder to open, LIST_NONE: one up.
static int browse(int sel)
{
    if (!read_dir())
        msg_box(k_title, "This folder could not be read. Run the storage check to see whether the card has a problem.");
    else if (!g->n)
        msg_box(k_title, "There is nothing in this folder.");
    else
        while ((sel = choose(sel)) != LIST_NONE)
        {
            if (g->e[sel].dir)
                return sel;
            check_file(g->names + g->e[sel].name);
        }
    return LIST_NONE;
}

void file_check(void)
{
    if (!plat_root()[0])
    {
        msg_box(k_title, "No card was found that DS Medic can read files from.");
        return;
    }
    g = calloc(1, sizeof(*g));
    if (!g)
    {
        msg_box(k_title, "Not enough memory.");
        return;
    }
    char from[256] = ""; // the folder that was left: the list goes back to it
    int sel = 0;
    for (;;)
    {
        const int i = browse(sel);
        sel = 0;
        if (i != LIST_NONE)
        {
            folder_open(g->names + g->e[i].name);
            continue;
        }
        char *slash = strrchr(g->dir, '/');
        if (!slash || plat_quit_requested())
            break;
        dm_strlcpy(from, slash + 1, sizeof(from));
        *slash = 0;
        if (read_dir())
            sel = entry_named(from);
    }
    free(g);
    g = NULL;
}
