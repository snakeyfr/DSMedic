// DS Medic - lists: rows with an icon, a name and what there is to say about
// it. They are scrolled with the stylus or the D-pad; a tap or A chooses.
// SPDX-License-Identifier: MIT
#include "app.h"
#include "lang.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define HEAD_H 18
#define ROW_H 25
#define NOTE_H 33
#define DRAG 5 // a stylus that moves less than this is a tap

static int row_at(const ui_list *l, int i, list_row *r)
{
    *r = (list_row){ .icon = ICO_NONE };
    l->row(l->ctx, i, r);
    return r->head ? HEAD_H : r->note ? NOTE_H : ROW_H;
}

// Where row i begins, from the top of the list.
static int row_y(const ui_list *l, int i)
{
    list_row r;
    int y = 0;
    for (int k = 0; k < i; k++)
        y += row_at(l, k, &r);
    return y;
}

// The row at y, LIST_NONE below the last one.
static int row_under(const ui_list *l, int y)
{
    list_row r;
    for (int i = 0; i < l->n; i++)
    {
        y -= row_at(l, i, &r);
        if (y < 0)
            return i;
    }
    return LIST_NONE;
}

static bool is_head(const ui_list *l, int i)
{
    list_row r;
    row_at(l, i, &r);
    return r.head;
}

static void scroll_to(ui_list *l, int y)
{
    y = DM_CLAMP(y, 0, DM_MAX(l->height - l->h, 0));
    l->redraw |= y != l->scroll;
    l->scroll = y;
}

// Scrolls as little as needed to have the chosen row in view, with the heading above it.
static void show_choice(ui_list *l)
{
    list_row r;
    const int y = row_y(l, l->sel), h = row_at(l, l->sel, &r);
    const int above = l->sel > 0 && is_head(l, l->sel - 1) ? HEAD_H : 0;
    if (y - above < l->scroll)
        scroll_to(l, y - above);
    else if (y + h > l->scroll + l->h)
        scroll_to(l, y + h - l->h);
}

void list_open(ui_list *l, int n, void (*row)(void *ctx, int i, list_row *r), void *ctx, int y, int h, int sel)
{
    *l = (ui_list){ .n = n, .row = row, .ctx = ctx, .y = y, .h = h, .redraw = true };
    l->height = row_y(l, n);
    if (!n)
        return;
    l->sel = DM_CLAMP(sel, 0, n - 1);
    while (l->sel < n - 1 && is_head(l, l->sel))
        l->sel++;
    show_choice(l);
}

void list_update(ui_list *l, int n)
{
    l->n = n;
    l->height = row_y(l, n);
    l->sel = DM_CLAMP(l->sel, 0, DM_MAX(n - 1, 0));
    l->redraw = true;
    scroll_to(l, l->scroll);
}

// ---------------------------------------------------------------------------
// drawing

// A switch, with the word next to it: its colour alone does not say it to everybody. Returns where it begins.
static int switch_draw(int right, int y, int h, bool on)
{
    const char *word = on ? "ON" : "OFF";
    const int x = right - 24 - 5 - ui_width(&font_small, word), top = y + (h - 13) / 2;
    ui_text(SCR_BOT, &font_small, x, ui_middle(&font_small, y, h), C_DIM, word);
    ui_round(SCR_BOT, right - 24, top, 24, 13, 6, on ? C_ACC : C_DIMMER);
    ui_round(SCR_BOT, on ? right - 12 : right - 22, top + 2, 10, 9, 4, on ? C_ON_ACC : C_PANEL);
    return x;
}

// What stands at the right end of a row. Returns where it begins.
static int row_end(const list_row *r, int y, int h)
{
    int x = SCR_W - 12;
    if (r->toggle != LIST_NO_SWITCH)
        return switch_draw(x, y, h, r->toggle == LIST_ON) - 5;
    if (r->mark != ST_NONE)
    {
        x -= 16;
        ui_icon(SCR_BOT, ui_status_icon(r->mark), UI_NORMAL, x, y + (h - 16) / 2, ui_status_color(r->mark));
        x -= 4;
    }
    if (r->value)
    {
        const uint16_t c = r->value_color ? r->value_color : C_DIM;
        const int w = r->raw ? ui_width_raw(&font_small, r->value) : ui_width(&font_small, r->value);
        x -= w;
        const int ty = ui_middle(&font_small, y, h);
        if (r->raw)
            ui_text_raw(SCR_BOT, &font_small, x, ty, c, r->value);
        else
            ui_text(SCR_BOT, &font_small, x, ty, c, r->value);
        x -= 5;
    }
    else if (r->mark == ST_NONE)
    {
        x -= 7;
        ui_text(SCR_BOT, &font_text, x, ui_middle(&font_text, y, h), C_DIMMER, G_NEXT);
        x -= 4;
    }
    return x;
}

static void row_text(const ui_font *f, int x, int y, int w, uint16_t c, const char *s, bool raw)
{
    if (raw)
        ui_text_fit_raw(SCR_BOT, f, x, y, w, c, s);
    else
        ui_text_fit(SCR_BOT, f, x, y, w, c, s);
}

static void row_draw(const list_row *r, int y, int h, bool on)
{
    if (r->head)
    {
        ui_rect(SCR_BOT, 0, y, SCR_W, h, C_PANEL2);
        ui_text(SCR_BOT, &font_small, 10, ui_middle(&font_small, y, h), C_ACC_L, r->label);
        return;
    }
    if (on)
        ui_round(SCR_BOT, 3, y + 1, SCR_W - 10, h - 3, 7, C_SEL);
    ui_hline(SCR_BOT, r->icon == ICO_NONE ? 10 : 36, y + h - 1, SCR_W - 46, ui_mix(C_PANEL, C_LINE, 130));
    int x = 11;
    if (r->icon != ICO_NONE)
    {
        const uint16_t c = r->off ? C_DIMMER : r->icon_color ? r->icon_color : C_ACC_L;
        ui_round(SCR_BOT, 8, y + (h - 1 - 21) / 2, 22, 21, 6, on ? C_PANEL : C_PANEL2);
        ui_icon(SCR_BOT, r->icon, UI_NORMAL, 11, y + (h - 1 - 21) / 2 + 3, c);
        x = 36;
    }
    const int w = row_end(r, y, h - 1) - x;
    const uint16_t c = r->off ? C_DIMMER : on ? C_ON_SEL : C_TEXT;
    if (!r->note)
    {
        row_text(&font_bold, x, ui_middle(&font_bold, y, h - 1), w, c, r->label, r->raw);
        return;
    }
    row_text(&font_bold, x, y + 3, w, c, r->label, r->raw);
    row_text(&font_small, x, y + 17, w, r->off ? C_DIMMER : C_DIM, r->note, r->raw);
}

void list_draw(ui_list *l)
{
    if (!l->redraw)
        return;
    l->redraw = false;
    ui_clip(0, l->y, SCR_W, l->h);
    int y = l->y - l->scroll;
    for (int i = 0; i < l->n && y < l->y + l->h; i++)
    {
        list_row r;
        const int h = row_at(l, i, &r);
        if (y + h > l->y)
        {
            ui_rect(SCR_BOT, 0, y, SCR_W, h, C_PANEL);
            row_draw(&r, y, h, i == l->sel);
        }
        y += h;
    }
    if (y < l->y + l->h)
        ui_rect(SCR_BOT, 0, y, SCR_W, l->y + l->h - y, C_PANEL);
    if (l->height > l->h)
    {
        const int bar = DM_MAX(l->h * l->h / l->height, 12);
        ui_round(SCR_BOT, SCR_W - 5, l->y + (l->h - bar) * l->scroll / (l->height - l->h), 3, bar, 1, C_ACC);
    }
    ui_clip_off();
}

// ---------------------------------------------------------------------------
// input

// The next row in direction dir that is no heading, from row i on. After the last one comes the first.
static int step(const ui_list *l, int i, int dir)
{
    for (int k = 0; k < l->n; k++)
    {
        i = (i + dir + l->n) % l->n;
        if (!is_head(l, i))
            break;
    }
    return i;
}

static void move_choice(ui_list *l, uint32_t keys)
{
    int to = l->sel;
    if (keys & K_DOWN)
        to = step(l, to, 1);
    else if (keys & K_UP)
        to = step(l, to, -1);
    else if (keys & (K_LEFT | K_RIGHT)) // a screen further
    {
        const int y = row_y(l, to) + (keys & K_RIGHT ? l->h - NOTE_H : NOTE_H - l->h);
        to = y <= 0 ? 0 : row_under(l, y);
        if (to == LIST_NONE)
            to = l->n - 1;
        if (is_head(l, to))
            to = step(l, to, 1);
    }
    else
        return;
    l->redraw |= to != l->sel;
    l->sel = to;
    l->speed = 0;
    show_choice(l);
}

// The stylus: a tap chooses a row, anything longer moves the list, which rolls on a little when it is let go.
static int stylus(ui_list *l, const plat_input *in)
{
    if (in->down & K_TOUCH)
    {
        l->grabbed = in->py >= l->y && in->py < l->y + l->h;
        l->dragging = false;
        l->speed = 0;
        l->grab_y = in->py;
        l->grab_scroll = l->scroll;
        const int i = l->grabbed ? row_under(l, in->py - l->y + l->scroll) : LIST_NONE;
        if (i == LIST_NONE || is_head(l, i))
            return LIST_NONE;
        l->redraw |= i != l->sel;
        l->sel = i;
        return LIST_NONE;
    }
    if (in->touching && l->grabbed)
    {
        const int by = in->py - l->grab_y, before = l->scroll;
        l->dragging |= abs(by) > DRAG;
        if (l->dragging)
            scroll_to(l, l->grab_scroll - by);
        l->speed = (l->speed + (l->scroll - before) * 16) / 2;
        return LIST_NONE;
    }
    if (l->grabbed) // let go
    {
        l->grabbed = false;
        if (l->dragging)
            return LIST_NONE;
        const int i = row_under(l, l->grab_y - l->y + l->scroll);
        return i != LIST_NONE && !is_head(l, i) ? i : LIST_NONE;
    }
    if (l->speed)
    {
        scroll_to(l, l->scroll + l->speed / 16);
        l->speed = l->speed * 7 / 8;
    }
    return LIST_NONE;
}

int list_input(ui_list *l)
{
    const plat_input *in = plat_in();
    if (in->down)
        app_entropy(in, sizeof(*in));
    if (!l->n)
        return LIST_NONE;
    move_choice(l, in->repeat);
    const int tapped = stylus(l, in);
    return in->down & K_A ? l->sel : tapped;
}

// ---------------------------------------------------------------------------
// menus

void top_describe(const char *title, ui_icon_id icon, const char *name, const char *desc, int sec)
{
    top_page(title);
    ui_card(SCR_TOP, 8, 28, SCR_W - 16, 154);
    ui_round(SCR_TOP, 18, 37, 36, 36, 9, C_ACC);
    ui_icon(SCR_TOP, icon, UI_BIG, 24, 43, C_ON_ACC);
    const ui_font *f = ui_width(&font_big, name) <= 180 ? &font_big : &font_bold;
    char lines[2][UI_LINE];
    const int n = ui_wrap(f, name, 180, lines, 2);
    for (int i = 0; i < n; i++)
        ui_text_raw(SCR_TOP, f, 62, 55 - (f->h * n) / 2 + i * f->step, C_TEXT, lines[i]);
    const bool result = sec >= 0 && sec < SEC_COUNT && A.sec[sec].ran;
    ui_text_box(SCR_TOP, 18, 82, SCR_W - 36, result ? 72 : 94, C_TEXT, desc ? desc : "");
    if (!result)
        return;
    const dm_section *s = &A.sec[sec];
    ui_hline(SCR_TOP, 18, 159, SCR_W - 36, C_LINE);
    ui_icon(SCR_TOP, ui_status_icon(s->status), UI_SMALL, 18, 165, ui_status_color(s->status));
    ui_text_fit_raw(SCR_TOP, &font_text, 34, 163, SCR_W - 52, C_DIM, sec_summary_shown(s));
}

typedef struct
{
    const menu_item *items;
} menu_ctx;

static void menu_row(void *ctx, int i, list_row *r)
{
    const menu_item *it = &((const menu_ctx *)ctx)->items[i];
    r->label = it->label;
    r->note = it->note;
    r->icon = it->icon;
    r->icon_color = it->icon_color;
    r->off = it->why != NULL;
    r->value = it->value;
    r->toggle = it->toggle;
    r->head = it->head;
    if (it->sec >= 0 && it->sec < SEC_COUNT && A.sec[it->sec].ran)
        r->mark = A.sec[it->sec].status;
}

static void menu_top(const char *title, const menu_item *it)
{
    top_describe(title, it->icon, it->name ? it->name : it->label, it->why ? it->why : it->desc, it->sec);
}

typedef struct
{
    const char *title;
    const menu_item *items;
    void (*draw_top)(int i);
    ui_list list;
    int shown; // the entry that is on the top screen, -1: nothing is drawn yet
} menu;

static menu menu_open_list(const char *title, const menu_item *items, int n, int sel, void (*draw_top)(int i),
                           menu_ctx *ctx)
{
    menu m = { .title = title, .items = items, .draw_top = draw_top, .shown = -1 };
    ctx->items = items;
    list_open(&m.list, n, menu_row, ctx, 0, FOOT_Y - 2, sel);
    return m;
}

// Draws what has changed. True: the whole page has to be drawn, so the caller adds what is below the list.
static bool menu_draw(menu *m)
{
    const bool all = m->shown < 0 || (m->draw_top && m->list.sel != m->shown); // the picker of the colours changes them
    if (m->list.sel != m->shown)
    {
        if (m->draw_top)
            m->draw_top(m->list.sel);
        else
            menu_top(m->title, &m->items[m->list.sel]);
        m->shown = m->list.sel;
    }
    m->list.redraw |= all;
    list_draw(&m->list);
    return all;
}

// The entry that was chosen, LIST_NONE when none was. One that is not possible says why.
static int menu_input(menu *m)
{
    const int i = list_input(&m->list);
    if (i == LIST_NONE)
        return i;
    const menu_item *it = &m->items[i];
    if (it->why)
    {
        msg_box(it->name ? it->name : it->label, it->why);
        m->shown = -1;
        return LIST_NONE;
    }
    list_draw(&m->list);
    wait_release();
    return i;
}

int menu_pick_ex(const char *title, const menu_item *items, int n, int *sel, void (*draw_top)(int i),
                 const page_button *more)
{
    const page_button buttons[2] = { BACK_BUTTON, more ? *more : (page_button){ 0 } };
    const int nb = more ? 2 : 1;
    menu_ctx ctx;
    menu m = menu_open_list(title, items, n, *sel, draw_top, &ctx);
    wait_release();
    for (;;)
    {
        const int before = m.shown;
        if (menu_draw(&m))
            buttons_draw(buttons, nb);
        if (m.shown != before)
            plat_snapshot(title);
        top_refresh();
        plat_frame();
        const uint32_t key = buttons_input(buttons, nb);
        if (key || plat_quit_requested())
        {
            wait_release();
            return key == K_B || !key ? -1 : MENU_BUTTON;
        }
        const int i = menu_input(&m);
        *sel = m.list.sel;
        if (i != LIST_NONE)
            return i;
    }
}

int menu_pick(const char *title, const menu_item *items, int n, int *sel, void (*draw_top)(int i))
{
    return menu_pick_ex(title, items, n, sel, draw_top, NULL);
}

int tab_pick(page_tab open, const char *title, const menu_item *items, int n, int *sel, void (*draw_top)(int i),
             page_tab *next)
{
    menu_ctx ctx;
    menu m = menu_open_list(title, items, n, *sel, draw_top, &ctx);
    wait_release();
    for (;;)
    {
        const int before = m.shown;
        if (menu_draw(&m))
            tabs_draw(open);
        if (m.shown != before)
            plat_snapshot(title);
        top_refresh();
        plat_frame();
        if (tab_change(open, next))
            return LIST_NONE;
        const int i = menu_input(&m);
        *sel = m.list.sel;
        if (i != LIST_NONE)
            return i;
    }
}
