// DS Medic - on-screen keyboard for a short text (Send Feedback).
//
// The keys fill the touch screen; the text being typed is on the top screen.
// Tap a key with the stylus, or move the highlight with the D-pad and press
// A. B deletes (and, on an empty text, leaves), Y types a space, L or R is
// Shift (for the next letter), X switches between letters and symbols, START
// is Done and SELECT leaves without losing the text.
// SPDX-License-Identifier: MIT
#include "app.h"
#include "lang.h"

#include <stdio.h>
#include <string.h>

#define KB_X0 3
#define KB_Y0 21
#define KB_CW 25 // cell width: ten cells across
#define KB_RH 31 // row pitch
#define KB_KH 29 // key height
#define KB_MAX 48
#define KB_TEXT_MAX 300 // longest text it edits

enum
{
    KA_CHAR = 0,
    KA_SHIFT,
    KA_LAYER,
    KA_SPACE,
    KA_DEL,
    KA_DONE,
};

typedef struct
{
    int x, y, w, h;
    int act;
    char ch;
    int row;
} kb_key;

// Rows 0-3 of each layer (row 3 of the letters starts with Shift).
static const char *const k_rows[2][4] = {
    { "1234567890", "qwertyuiop", "asdfghjkl'", "zxcvbnm,." },
    { "1234567890", "!@#$%&*()-", "_=+/\\:;\"'|", "<>[]{}~^,." },
};

static kb_key key_at(int row, int cell, int cells, int act, char ch)
{
    kb_key k = { KB_X0 + cell * KB_CW, KB_Y0 + row * KB_RH, cells * KB_CW, KB_KH, act, ch, row };
    return k;
}

static int kb_build(int layer, kb_key *k)
{
    int n = 0;
    for (int r = 0; r < 4; r++)
    {
        int c = 0;
        if (r == 3 && layer == 0)
            k[n++] = key_at(r, c++, 1, KA_SHIFT, 0);
        for (const char *s = k_rows[layer][r]; *s; s++)
            k[n++] = key_at(r, c++, 1, KA_CHAR, *s);
    }
    k[n++] = key_at(4, 0, 2, KA_LAYER, 0);
    k[n++] = key_at(4, 2, 4, KA_SPACE, ' ');
    k[n++] = key_at(4, 6, 1, KA_CHAR, '?');
    k[n++] = key_at(4, 7, 1, KA_DEL, 0);
    k[n++] = key_at(4, 8, 2, KA_DONE, 0);
    return n;
}

static char shifted(char c, bool shift)
{
    return (shift && c >= 'a' && c <= 'z') ? (char)(c - 'a' + 'A') : c;
}

static void kb_label(const kb_key *k, int layer, bool shift, char *out, size_t len)
{
    switch (k->act)
    {
        case KA_SHIFT:
            snprintf(out, len, G_UP);
            break;
        case KA_LAYER:
            snprintf(out, len, "%s", layer ? "ABC" : "#+=");
            break;
        case KA_SPACE:
            dm_strlcpy(out, tr("Space"), len);
            break;
        case KA_DEL:
            dm_strlcpy(out, tr("Del"), len);
            break;
        case KA_DONE:
            dm_strlcpy(out, tr("Done"), len);
            break;
        default:
            snprintf(out, len, "%c", shifted(k->ch, shift));
            break;
    }
}

// The prompt and the text with a cursor (the last lines when it is long).
static void draw_text(const char *prompt, const char *buf)
{
    ui_round_rect(SCR_TOP, 6, 57, SCR_W - 12, 132, C_PANEL);
    char lines[16][64];
    int np = ui_wrap(prompt, 40, lines, 2);
    for (int i = 0; i < np; i++)
        ui_text(SCR_TOP, &font_small, 10, 60 + i * 11, C_DIM, lines[i]);
    ui_hline(SCR_TOP, 10, 84, SCR_W - 20, C_LINE);
    static char t[KB_TEXT_MAX + 4];
    snprintf(t, sizeof(t), "%s_", buf);
    int nl = ui_wrap_typed(t, 39, lines, 16);
    int first = nl > 9 ? nl - 9 : 0;
    for (int i = first; i < nl; i++)
        ui_textn(SCR_TOP, &font_small, 10, 88 + (i - first) * 11, C_TEXT, lines[i], -1);
}

static void draw_count(const char *title, size_t len, size_t max)
{
    char count[16];
    snprintf(count, sizeof(count), "%u/%u", (unsigned)len, (unsigned)max);
    bot_title(title, count);
}

static void draw_key(const kb_key *k, bool hot, int layer, bool shift)
{
    bool special = k->act != KA_CHAR;
    bool on = (k->act == KA_SHIFT && shift);
    uint16_t bg = hot ? C_ACC : on ? C_ACC_D : special ? C_PANEL : C_PANEL2;
    ui_box(SCR_BOT, k->x, k->y, k->w - 1, k->h - 1, hot ? C_ACC_L : C_LINE, bg);
    char l[8];
    kb_label(k, layer, shift, l, sizeof(l));
    ui_text_center(SCR_BOT, special ? &font_small : &font_bold, k->x + (k->w - 1) / 2, k->y + (k->h - 12) / 2,
                   hot ? C_ON_ACC : on ? C_WHITE : C_TEXT, l);
}

// What changed since the last drawing: only that is drawn again, so typing
// stays quick on the console.
enum
{
    KD_SEL = 1,  // the highlighted key moved
    KD_TEXT = 2, // the text (and the count)
    KD_KEYS = 4, // every key (Shift, letters or symbols)
    KD_ALL = 8,
};

// The key below or above k (dir +1/-1) nearest to its middle.
static int kb_vertical(const kb_key *keys, int nk, int sel, int dir)
{
    int row = keys[sel].row + dir;
    if (row < 0)
        row = 4;
    if (row > 4)
        row = 0;
    int mid = keys[sel].x + keys[sel].w / 2, best = sel, bd = 1 << 30;
    for (int i = 0; i < nk; i++)
    {
        if (keys[i].row != row)
            continue;
        int d = mid < keys[i].x ? keys[i].x - mid : mid >= keys[i].x + keys[i].w ? mid - keys[i].x - keys[i].w + 1 : 0;
        if (d < bd)
        {
            bd = d;
            best = i;
        }
    }
    return best;
}

// The keyboard on the screen, and the text typed with it.
typedef struct
{
    const char *title, *prompt;
    char *buf;
    size_t len, max;
    kb_key keys[KB_MAX];
    int nk, layer;
    bool shift;
    int sel, drawn_sel; // the chosen key, and the one that is drawn as chosen
    int dirty;          // KD_...: what has to be drawn again
} keyboard;

static void draw_keys(const keyboard *k)
{
    for (int i = 0; i < k->nk; i++)
        draw_key(&k->keys[i], i == k->sel, k->layer, k->shift);
}

static void draw_changes(keyboard *k)
{
    if (!k->dirty)
        return;
    if (k->dirty & KD_ALL)
    {
        top_header();
        draw_text(k->prompt, k->buf);
        ui_clear(SCR_BOT, C_BG);
        draw_count(k->title, k->len, k->max);
        draw_keys(k);
        bot_footer("B:del L/R:shift X:#+= START:done SEL:exit");
    }
    else
    {
        if (k->dirty & KD_TEXT)
        {
            draw_text(k->prompt, k->buf);
            draw_count(k->title, k->len, k->max);
        }
        if (k->dirty & KD_KEYS)
            draw_keys(k);
        else if (k->drawn_sel != k->sel)
        {
            draw_key(&k->keys[k->drawn_sel], false, k->layer, k->shift);
            draw_key(&k->keys[k->sel], true, k->layer, k->shift);
        }
    }
    k->drawn_sel = k->sel;
    plat_snapshot("keyboard");
    k->dirty = 0;
}

// The key under the stylus, or -1.
static int touched_key(const keyboard *k, const plat_input *in)
{
    for (int i = 0; i < k->nk; i++)
    {
        const kb_key *q = &k->keys[i];
        if (in->px >= q->x && in->px < q->x + q->w && in->py >= q->y && in->py < q->y + q->h)
            return i;
    }
    return -1;
}

// Buttons that stand for a key on the screen: its KA_ action, or -1.
static int button_action(const plat_input *in)
{
    if (in->repeat & K_B)
        return KA_DEL;
    if (in->repeat & K_Y)
        return KA_SPACE;
    if (in->down & (K_L | K_R))
        return KA_SHIFT;
    if (in->down & K_X)
        return KA_LAYER;
    if (in->down & K_START)
        return KA_DONE;
    return -1;
}

// The D-pad chooses a key.
static void move_choice(keyboard *k, const plat_input *in)
{
    if (in->repeat & K_LEFT)
        k->sel = k->sel > 0 ? k->sel - 1 : k->nk - 1;
    else if (in->repeat & K_RIGHT)
        k->sel = k->sel < k->nk - 1 ? k->sel + 1 : 0;
    else if (in->repeat & (K_UP | K_DOWN))
        k->sel = kb_vertical(k->keys, k->nk, k->sel, (in->repeat & K_UP) ? -1 : 1);
    else
        return;
    k->dirty |= KD_SEL;
}

static void type_char(keyboard *k, char ch)
{
    if (k->len < k->max)
    {
        k->buf[k->len++] = shifted(ch, k->shift);
        k->buf[k->len] = 0;
        k->dirty |= KD_TEXT;
    }
    if (k->shift && ch >= 'a' && ch <= 'z')
    {
        k->shift = false; // one capital letter for each Shift
        k->dirty |= KD_KEYS;
    }
}

static void press_key(keyboard *k, int act, char ch)
{
    k->dirty |= KD_SEL;
    switch (act)
    {
        case KA_CHAR:
        case KA_SPACE:
            type_char(k, ch);
            break;
        case KA_DEL:
            if (k->len)
            {
                k->buf[--k->len] = 0;
                k->dirty |= KD_TEXT;
            }
            break;
        case KA_SHIFT:
            k->shift = !k->shift;
            k->dirty |= KD_KEYS;
            break;
        case KA_LAYER:
            k->layer = !k->layer;
            k->nk = kb_build(k->layer, k->keys);
            if (k->sel >= k->nk)
                k->sel = k->nk - 1;
            k->dirty |= KD_KEYS;
            break;
        default:
            break;
    }
}

bool kbd_edit(const char *title, const char *prompt, char *buf, size_t cap)
{
    if (!cap)
        return false;
    keyboard k = { .title = title, .prompt = prompt, .buf = buf, .sel = 10, .dirty = KD_ALL }; // 10: 'q'
    k.max = cap - 1 < KB_TEXT_MAX ? cap - 1 : KB_TEXT_MAX;
    while (k.len < k.max && buf[k.len])
        k.len++;
    buf[k.len] = 0;
    k.nk = kb_build(k.layer, k.keys);
    k.drawn_sel = k.sel;
    wait_release();
    for (;;)
    {
        draw_changes(&k);
        top_refresh();
        plat_frame();
        if (plat_quit_requested())
            return false;
        const plat_input *in = plat_in();
        if (in->down)
            app_entropy(in, sizeof(*in));

        int act;
        char ch = ' '; // Y: space
        if (in->down & (K_TOUCH | K_A))
        {
            int key = (in->down & K_TOUCH) ? touched_key(&k, in) : k.sel;
            if (key < 0)
                continue;
            k.sel = key;
            act = k.keys[key].act;
            ch = k.keys[key].ch;
        }
        else if ((in->down & K_SELECT) || ((in->repeat & K_B) && !k.len))
        {
            wait_release();
            return false;
        }
        else
            act = button_action(in);

        if (act == KA_DONE)
        {
            wait_release();
            return true;
        }
        if (act >= 0)
            press_key(&k, act, ch);
        else
            move_choice(&k, in);
    }
}
