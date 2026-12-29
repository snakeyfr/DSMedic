// DS Medic - Tests > Card > Card Space (an unlocked feature): the folders
// and files of the card, the biggest first. It only reads. The adding up is in
// src/core/storage/space.c.
// SPDX-License-Identifier: MIT
#include "app.h"
#include "lang.h"
#include "space.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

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

static void top_draw(const opened *o)
{
    enum { X = 16, W = SCR_W - 2 * X };
    const dm_space *s = o->list[o->depth];
    char t[96], name[80], size[16];
    top_page(k_title);
    ui_card(SCR_TOP, 6, 24, SCR_W - 12, 163);
    if (o->depth)
        plain_name(o->list[o->depth - 1]->item[o->sel[o->depth - 1]].name, name, sizeof(name));
    else
        dm_strlcpy(name, tr("The whole card"), sizeof(name));
    ui_text_fit_raw(SCR_TOP, &font_big, X, 30, W, C_ACC_L, name);
    dm_fmt_size(size, sizeof(size), s->bytes);
    phrase(t, sizeof(t), "%s in %lu {2?file|files}", size, (unsigned long)s->files);
    ui_text(SCR_TOP, &font_bold, X, 56, C_TEXT, t);
    if (s->more)
    {
        phrase(t, sizeof(t), "%lu smaller {1?one is|ones are} not listed.", (unsigned long)s->more);
        ui_text(SCR_TOP, &font_small, X, 73, C_DIM, t);
    }
    if (s->n)
    {
        const dm_space_item *it = &s->item[o->sel[o->depth]];
        char lines[3][UI_LINE];
        plain_name(it->name, name, sizeof(name));
        const int n = ui_wrap_clip_raw(&font_text, name, W, lines, 3);
        ui_hline(SCR_TOP, X, 90, W, C_LINE);
        for (int i = 0; i < n; i++)
            ui_text_raw(SCR_TOP, &font_text, X, 96 + i * font_text.step, C_TEXT, lines[i]);
        ui_bar(SCR_TOP, X, 143, W, 8, s->bytes ? (int)(it->bytes * 100 / s->bytes) : 0, C_ACC, C_PANEL2);
        if (it->dir)
            ui_text(SCR_TOP, &font_small, X, 154, C_ACC_L, "A: open this folder");
    }
    if (s->incomplete)
        ui_text(SCR_TOP, &font_small, X, 169, C_WARN, "Some folders could not be read.");
}

static void item_row(void *ctx, int i, list_row *r)
{
    static char name[64], size[16], part[32];
    const opened *o = ctx;
    const dm_space *s = o->list[o->depth];
    const dm_space_item *it = &s->item[i];
    plain_name(it->name, name, sizeof(name));
    dm_fmt_size(size, sizeof(size), it->bytes);
    phrase(part, sizeof(part), "%d%% of this folder", s->bytes ? (int)(it->bytes * 100 / s->bytes) : 0);
    r->raw = true;
    r->label = name;
    r->note = tr(part);
    r->value = size;
    r->icon = it->dir ? ICO_FOLDER : ICO_FILE;
}

// Lets the user choose. Returns K_A to open the chosen folder, K_B to go back.
static uint32_t choose(opened *o)
{
    static const page_button k_up[] = { { K_B, "One folder up", false } }, k_back[] = { BACK_BUTTON };
    const page_button *button = o->depth ? k_up : k_back;
    const dm_space *s = o->list[o->depth];
    ui_list list;
    bot_page();
    buttons_draw(button, 1);
    list_open(&list, s->n, item_row, o, 0, FOOT_Y - 2, o->sel[o->depth]);
    list_draw(&list);
    if (!s->n)
        ui_text_center(SCR_BOT, &font_text, SCR_W / 2, 70, C_DIM, "There is nothing in this folder.");
    top_draw(o);
    plat_snapshot("card_space");
    wait_release();
    while (!plat_quit_requested())
    {
        top_refresh();
        plat_frame();
        if (buttons_input(button, 1))
            break;
        const int i = list_input(&list), before = o->sel[o->depth];
        o->sel[o->depth] = list.sel;
        list_draw(&list);
        if (i != LIST_NONE && s->item[i].dir)
            return K_A;
        if (list.sel != before)
        {
            top_draw(o);
            plat_snapshot("card_space");
        }
    }
    return K_B;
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
