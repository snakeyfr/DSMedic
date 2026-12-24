// DS Medic - All Tests > Card > Card Space (an unlocked feature): the folders
// and files of the card, the biggest first. It only reads. The adding up is in
// src/core/storage/space.c.
// SPDX-License-Identifier: MIT
#include "app.h"
#include "lang.h"
#include "space.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define ROWS 10
#define ROW_Y 20
#define ROW_H 15
#define DEEP 12 // folders inside folders

static const char k_title[] = "Card Space";

// The folders that are open, from the card itself to the one on the screen. Going back needs no new adding up.
typedef struct
{
    dm_space *list[DEEP];
    int sel[DEEP];
    int depth;
} opened;

// Long file names can have letters that the font does not.
static void plain_name(const char *name, char *out, size_t len)
{
    size_t n = 0;
    for (const unsigned char *p = (const unsigned char *)name; *p && n + 1 < len; p++)
        if (*p < 0x80 || *p >= 0xC0) // one mark for a character of several bytes
            out[n++] = *p >= 0x20 && *p < 0x7F ? (char)*p : '?';
    out[n] = 0;
}

static void draw_top(const opened *o)
{
    const dm_space *s = o->list[o->depth];
    char t[96], name[80], size[16];
    top_header();
    ui_round_rect(SCR_TOP, 6, 60, SCR_W - 12, 112, C_PANEL);
    if (o->depth)
        plain_name(o->list[o->depth - 1]->item[o->sel[o->depth - 1]].name, name, sizeof(name));
    else
        dm_strlcpy(name, tr("The whole card"), sizeof(name));
    ui_textn(SCR_TOP, &font_bold, 14, 66, C_ACC_L, name, 30);
    dm_fmt_size(size, sizeof(size), s->bytes);
    phrase(t, sizeof(t), "%s in %lu {2?file|files}", size, (unsigned long)s->files);
    ui_text(SCR_TOP, &font_small, 14, 82, C_TEXT, t);
    if (s->more)
    {
        phrase(t, sizeof(t), "%lu smaller {1?one is|ones are} not listed.", (unsigned long)s->more);
        ui_text(SCR_TOP, &font_small, 14, 92, C_DIM, t);
    }
    if (s->n)
    {
        const dm_space_item *it = &s->item[o->sel[o->depth]];
        char lines[3][64];
        plain_name(it->name, name, sizeof(name));
        int n = ui_wrap_clip(name, 38, lines, 3);
        for (int i = 0; i < n; i++)
            ui_text(SCR_TOP, &font_small, 14, 106 + i * 11, C_DIM, lines[i]);
        if (it->dir)
            ui_text(SCR_TOP, &font_small, 14, 142, C_ACC_L, "A: open this folder");
    }
    if (s->incomplete)
        ui_text(SCR_TOP, &font_small, 14, 156, C_WARN, "Some folders could not be read.");
}

static void draw_row(const dm_space_item *it, int y, uint64_t biggest, bool on)
{
    char name[40], size[16];
    if (on)
        ui_round_rect(SCR_BOT, 3, y - 2, SCR_W - 6, ROW_H, C_SEL);
    plain_name(it->name, name, sizeof(name) - 1);
    if (it->dir)
        strcat(name, "/");
    ui_text_fit(SCR_BOT, &font_small, 8, y, on ? C_ON_SEL : C_TEXT, name, 22);
    ui_bar(SCR_BOT, 146, y + 2, 50, 6, biggest ? (int)(it->bytes * 100 / biggest) : 0, C_ACC, C_PANEL2);
    dm_fmt_size(size, sizeof(size), it->bytes);
    ui_text_right(SCR_BOT, &font_small, SCR_W - 8, y, on ? C_ON_SEL : C_DIM, size);
}

static void draw(const opened *o, int first)
{
    const dm_space *s = o->list[o->depth];
    draw_top(o);
    ui_clear(SCR_BOT, C_BG);
    bot_title(k_title, "");
    for (int r = 0; r < ROWS && first + r < s->n; r++)
        draw_row(&s->item[first + r], ROW_Y + 2 + r * ROW_H, s->item[0].bytes, first + r == o->sel[o->depth]);
    if (!s->n)
        ui_text_center(SCR_BOT, &font_small, SCR_W / 2, 80, C_DIM, "There is nothing in this folder.");
    bot_footer(o->depth ? "A: open  B: one folder up  " G_UP G_DOWN ": choose" : "A: open  B: back  " G_UP G_DOWN ": choose");
}

// Lets the user choose. Returns K_A to open the chosen folder, K_B to go back.
static uint32_t choose(opened *o)
{
    const dm_space *s = o->list[o->depth];
    int *sel = &o->sel[o->depth], first = 0;
    bool fresh = true;
    wait_release();
    for (;;)
    {
        first = DM_CLAMP(first, *sel - ROWS + 1, *sel);
        if (fresh)
            draw(o, first);
        fresh = false;
        plat_snapshot("card_space");
        top_refresh();
        plat_frame();
        const plat_input *in = plat_in();
        int old = *sel;
        if (in->down & K_B)
            return K_B;
        for (int r = 0; r < ROWS && first + r < s->n; r++)
            if (hit(0, ROW_Y + r * ROW_H, SCR_W, ROW_H))
            {
                if (first + r == old && s->item[old].dir)
                    return K_A;
                *sel = first + r;
            }
        if ((in->down & K_A) && s->n && s->item[old].dir)
            return K_A;
        if (in->repeat & K_DOWN)
            ++*sel;
        if (in->repeat & K_UP)
            --*sel;
        *sel = DM_CLAMP(*sel, 0, DM_MAX(s->n - 1, 0));
        fresh = *sel != old;
    }
}

// Adds up a folder and shows it. False: it stays closed.
static bool open_folder(opened *o, dm_fat *v, int depth, uint32_t cluster)
{
    dm_space *s = depth < DEEP ? malloc(sizeof(*s)) : NULL;
    if (!s)
    {
        msg_box(k_title, depth < DEEP ? "Not enough memory." : "This folder is too deep inside the others.");
        return false;
    }
    work_begin(k_title, "Adding up the files...");
    bool ok = dm_space_folder(v, cluster, work_progress_cb, NULL, s);
    work_end();
    if (!ok)
    {
        free(s);
        return false;
    }
    o->list[depth] = s;
    o->sel[depth] = 0;
    o->depth = depth;
    return true;
}

void card_space(void)
{
    const dm_blockdev *card = plat_bd_card();
    dm_fat *v = malloc(sizeof(*v));
    dm_mbr mbr;
    opened o = { .depth = -1 };
    if (!card || !v || dm_fat_mount_auto(v, card, &mbr) != DM_FAT_OK)
        msg_box(k_title, "The card's file system could not be opened.");
    else
        open_folder(&o, v, 0, 0);
    while (o.depth >= 0)
    {
        if (choose(&o) == K_A)
            open_folder(&o, v, o.depth + 1, o.list[o.depth]->item[o.sel[o.depth]].cluster);
        else
            free(o.list[o.depth--]);
    }
    free(v);
}
