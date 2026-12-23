// DS Medic in the simulator - what is on the screens: a picture of both
// (NNN_name.png), the text on them next to it (NNN_name.txt), and a list of
// texts that do not fit or are drawn over each other (clipped.txt).
// SPDX-License-Identifier: MIT
#include "sim.h"
#include "ui.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define GAP 6
static int g_shot_no;
uint32_t last_shot_hash;

uint32_t screens_hash(void)
{
    uint32_t h = 2166136261u;
    for (int s = 0; s < 2; s++)
    {
        const uint16_t *fb = ui_fb(s);
        for (int i = 0; i < SCR_W * SCR_H; i += 3)
            h = (h ^ fb[i]) * 16777619u;
    }
    return h;
}

// The text on each screen (simulator): what ui_text drew since the screen was
// last cleared, saved as NNN_name.txt next to each screenshot.
#define TEXTLOG_MAX 160
typedef struct
{
    int16_t x, y;
    char s[96];
} textlog_ent;
static textlog_ent g_textlog[2][TEXTLOG_MAX];
static int g_ntextlog[2];

void plat_screen_cleared(int scr)
{
    g_ntextlog[scr & 1] = 0;
}

// A filled box (not a thin line) hides the text that starts inside it.
void plat_area_filled(int scr, int x, int y, int w, int h)
{
    if (w < 4 || h < 4)
        return;
    scr &= 1;
    int k = 0;
    for (int i = 0; i < g_ntextlog[scr]; i++)
    {
        const textlog_ent *e = &g_textlog[scr][i];
        if (e->x >= x && e->x < x + w && e->y >= y && e->y < y + h)
            continue;
        g_textlog[scr][k++] = *e;
    }
    g_ntextlog[scr] = k;
}

void plat_text_drawn(int scr, int x, int y, const char *s, int maxchars)
{
    scr &= 1;
    textlog_ent *e = NULL;
    for (int i = 0; i < g_ntextlog[scr]; i++)
        if (g_textlog[scr][i].x == x && g_textlog[scr][i].y == y)
            e = &g_textlog[scr][i]; // drawn again at the same place
    if (!e)
    {
        if (g_ntextlog[scr] == TEXTLOG_MAX)
            return;
        e = &g_textlog[scr][g_ntextlog[scr]++];
    }
    e->x = (int16_t)x;
    e->y = (int16_t)y;
    size_t n = strlen(s);
    if (maxchars >= 0 && n > (size_t)maxchars)
        n = (size_t)maxchars;
    if (n > sizeof(e->s) - 1)
        n = sizeof(e->s) - 1;
    for (size_t i = 0; i < n; i++)
        e->s[i] = s[i] == '\n' ? ' ' : s[i];
    e->s[n] = 0;
}

static int textlog_cmp(const void *a, const void *b)
{
    const textlog_ent *p = a, *q = b;
    return p->y != q->y ? p->y - q->y : p->x - q->x;
}

static void save_text(const char *png_path)
{
    char path[1100];
    dm_strlcpy(path, png_path, sizeof(path));
    char *dot = strrchr(path, '.');
    if (!dot)
        return;
    strcpy(dot, ".txt");
    FILE *f = fopen(path, "w");
    if (!f)
        return;
    for (int scr = 0; scr < 2; scr++)
    {
        textlog_ent sorted[TEXTLOG_MAX];
        int n = g_ntextlog[scr];
        memcpy(sorted, g_textlog[scr], sizeof(textlog_ent) * (size_t)n);
        qsort(sorted, (size_t)n, sizeof(sorted[0]), textlog_cmp);
        fprintf(f, "[%s]\n", scr == SCR_TOP ? "top" : "bottom");
        for (int i = 0; i < n; i++)
            fprintf(f, "%3d,%3d %s\n", sorted[i].x, sorted[i].y, sorted[i].s);
    }
    fclose(f);
}

void save_shot(const char *name)
{
    int w = SCR_W, h = SCR_H * 2 + GAP;
    uint8_t *rgb = malloc((size_t)w * h * 3);
    for (int y = 0; y < h; y++)
    {
        for (int x = 0; x < w; x++)
        {
            uint8_t *p = rgb + ((size_t)y * w + x) * 3;
            uint16_t c;
            if (y < SCR_H)
                c = ui_fb(SCR_TOP)[y * SCR_W + x];
            else if (y < SCR_H + GAP)
                c = RGB15C(0x30, 0x30, 0x30);
            else
                c = ui_fb(SCR_BOT)[(y - SCR_H - GAP) * SCR_W + x];
            if (!(c & 0x8000))
                c = 0; // transparent pixels show the black backdrop
            int r = c & 31, g = (c >> 5) & 31, bl = (c >> 10) & 31;
            p[0] = (uint8_t)((r << 3) | (r >> 2));
            p[1] = (uint8_t)((g << 3) | (g >> 2));
            p[2] = (uint8_t)((bl << 3) | (bl >> 2));
        }
    }
    char path[1100];
    snprintf(path, sizeof(path), "%s/%03d_%s.png", O.out, g_shot_no++, name);
    for (char *q = path + strlen(O.out) + 1; *q; q++)
        if (*q == ' ' || *q == '/' || *q == '&' || *q == '(' || *q == ')')
            *q = '_';
    write_png(path, w, h, rgb);
    save_text(path);
    free(rgb);
    last_shot_hash = screens_hash();
    char log[1100];
    snprintf(log, sizeof(log), "%s/screens.txt", O.out);
    FILE *f = fopen(log, "a");
    if (f)
    {
        fprintf(f, "%s\n", path + strlen(O.out) + 1);
        fclose(f);
    }
}

void plat_text_issue(const char *kind, int scr, int x, int y, const char *s)
{
    // one line per distinct text, so the scenario runner can flag layout bugs
    static uint32_t seen[256];
    static int nseen;
    uint32_t h = 2166136261u;
    for (const char *p = kind; *p; p++)
        h = (h ^ (uint8_t)*p) * 16777619u;
    for (const char *p = s; *p; p++)
        h = (h ^ (uint8_t)*p) * 16777619u;
    for (int i = 0; i < nseen; i++)
        if (seen[i] == h)
            return;
    if (nseen < 256)
        seen[nseen++] = h;
    char path[1100];
    snprintf(path, sizeof(path), "%s/clipped.txt", O.out);
    FILE *f = fopen(path, "a");
    if (!f)
        return;
    char vis[160];
    size_t o = 0;
    for (const char *p = s; *p && o + 5 < sizeof(vis); p++)
        o += (size_t)snprintf(vis + o, sizeof(vis) - o, (uint8_t)*p >= 0x80 || *p == '\n' ? "\\x%02X" : "%c",
                              (uint8_t)*p);
    fprintf(f, "%s\t%s\t%s\t%d,%d\t%s\n", kind, last_screen(), scr < 0 ? "box" : scr == SCR_TOP ? "top" : "bottom", x, y,
            vis);
    fclose(f);
}
