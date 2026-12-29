// DS Medic - letters, words and lines.
//
// The letters are shapes with 16 steps from "not there" to "there" for each
// pixel (made by tools/gen_assets.py). Widths are in pixels everywhere,
// because every letter has its own.
// SPDX-License-Identifier: MIT
#include "lang.h"
#include "plat.h"
#include "ui_parts.h"

#include <stdarg.h>
#include <stdio.h>
#include <string.h>

// Where a letter is in the tables of a font: the 95 of ASCII, 16 signs from
// 0x80 on, and the letters of Western Europe from 0xA0 on.
static int place(unsigned char ch)
{
    if (ch >= 0xA0)
        return 95 + 16 + ch - 0xA0;
    if (ch >= 0x80)
        return ch < 0x90 ? 95 + ch - 0x80 : '?' - ' ';
    return ch >= ' ' && ch < 0x7F ? ch - ' ' : '?' - ' ';
}

void ui_draw_shape(int scr, int x, int y, int w, int h, const uint8_t *px, uint16_t c)
{
    const int row = (w + 1) / 2;
    const int i0 = DM_MAX(ui_clip_box.x0 - x, 0), i1 = DM_MIN(ui_clip_box.x1 - x, w);
    const int j0 = DM_MAX(ui_clip_box.y0 - y, 0), j1 = DM_MIN(ui_clip_box.y1 - y, h);
    if (i0 >= i1 || j0 >= j1)
        return;
    // Most letters stand on one colour: its 15 mixtures with c are worked out once.
    uint16_t mixed[16];
    int behind = -1;
    for (int j = j0; j < j1; j++)
    {
        const uint8_t *src = px + j * row;
        uint16_t *dst = ui_fb(scr) + (y + j) * SCR_W + x;
        for (int i = i0; i < i1; i++)
        {
            const int a = src[i >> 1] >> (i & 1 ? 4 : 0) & 15;
            if (!a)
                continue;
            if (a == 15)
                dst[i] = c;
            else
            {
                if (dst[i] != behind)
                {
                    behind = dst[i];
                    for (int k = 1; k < 15; k++)
                        mixed[k] = ui_mix((uint16_t)behind, c, k * 256 / 15);
                }
                dst[i] = mixed[a];
            }
            if (a >= 8)
                ui_text_pixel(scr, x + i, y + j);
        }
    }
    ui_mark(scr, y + j0, j1 - j0);
}

int ui_text_raw(int scr, const ui_font *f, int x, int y, uint16_t c, const char *s)
{
    const bool scrolled = ui_clip_box.y0 > 0 || ui_clip_box.y1 < SCR_H; // in a list, a line may end at the edge
    bool cut_off = false;
    ui_text_begins(scr, x, y, s);
    for (const char *p = s; *p; p++)
    {
        const int i = place((unsigned char)*p);
        const ui_glyph *g = &f->glyph[i];
        if (g->w)
        {
            const int gx = x + g->x, gy = y + g->y;
            cut_off |= gx < 0 || gx + g->w > SCR_W || (!scrolled && (gy < 0 || gy + g->h > SCR_H));
            ui_draw_shape(scr, gx, gy, g->w, g->h, f->px + g->px, c);
        }
#ifdef DM_SIM
        if (!f->adv[i] || (*p != '?' && i == '?' - ' '))
            plat_text_issue("missing glyph", scr, x, y, s);
#endif
        x += f->adv[i];
    }
    ui_text_ends(scr, cut_off);
    return x;
}

int ui_text(int scr, const ui_font *f, int x, int y, uint16_t c, const char *s)
{
    return ui_text_raw(scr, f, x, y, c, tr(s));
}

int ui_textf(int scr, const ui_font *f, int x, int y, uint16_t c, const char *fmt, ...)
{
    char buf[256];
    va_list ap;
    va_start(ap, fmt);
    vsay(buf, sizeof(buf), fmt, ap);
    va_end(ap);
    return ui_text_raw(scr, f, x, y, c, buf);
}

static int width_of(const ui_font *f, const char *s, size_t n)
{
    int w = 0;
    for (size_t i = 0; i < n; i++)
        w += f->adv[place((unsigned char)s[i])];
    return w;
}

int ui_width_raw(const ui_font *f, const char *s)
{
    return width_of(f, s, strlen(s));
}

int ui_width(const ui_font *f, const char *s)
{
    return ui_width_raw(f, tr(s));
}

void ui_text_center(int scr, const ui_font *f, int cx, int y, uint16_t c, const char *s)
{
    s = tr(s);
    ui_text_raw(scr, f, cx - ui_width_raw(f, s) / 2, y, c, s);
}

void ui_text_right(int scr, const ui_font *f, int right, int y, uint16_t c, const char *s)
{
    s = tr(s);
    ui_text_raw(scr, f, right - ui_width_raw(f, s), y, c, s);
}

int ui_middle(const ui_font *f, int y, int h)
{
    return y + (h - f->caps + 1) / 2 - (f->base - f->caps);
}

void ui_text_inside(int scr, const ui_font *f, int x, int y, int w, int h, uint16_t c, const char *s)
{
#ifdef DM_SIM
    if (ui_width(f, s) > w - 2)
        plat_text_issue("wider than its button", scr, x, y, tr(s));
#endif
    ui_text_center(scr, f, x + w / 2, ui_middle(f, y, h), c, s);
}

// ---------------------------------------------------------------------------
// lines

// How many letters of s fit in w pixels, up to a line break.
static size_t fits(const ui_font *f, const char *s, int w)
{
    size_t n = 0;
    while (s[n] && s[n] != '\n' && n < UI_LINE - 1)
    {
        w -= f->adv[place((unsigned char)s[n])];
        if (w < 0)
            break;
        n++;
    }
    return n;
}

static void put_line(char *out, const char *s, size_t n)
{
    while (n && s[n - 1] == ' ')
        n--;
    memcpy(out, s, n);
    out[n] = 0;
}

// *rest: the text that did not fit in max_lines lines ("" when all did).
static int wrap(const ui_font *f, const char *s, int w, char out[][UI_LINE], int max_lines, const char **rest)
{
    int lines = 0;
    while (*s && lines < max_lines)
    {
        size_t n = fits(f, s, w);
        if (!n && *s != '\n')
            n = 1; // not even one letter fits
        if (s[n] && s[n] != '\n' && s[n] != ' ')
        {
            size_t cut = n;
            while (cut > 0 && s[cut - 1] != ' ')
                cut--;
            if (cut > n / 3)
                n = cut; // else a very long word: it is split
        }
        put_line(out[lines++], s, n);
        s += n;
        if (*s == '\n')
            s++;
        else
            while (*s == ' ')
                s++;
    }
    while (*s == ' ' || *s == '\n')
        s++;
    *rest = s;
    return lines;
}

int ui_wrap_raw(const ui_font *f, const char *s, int w, char out[][UI_LINE], int max_lines)
{
    const char *rest;
    const int n = wrap(f, s, w, out, max_lines, &rest);
#ifdef DM_SIM
    if (*rest) // text that does not fit its box is lost: the scenario runner flags it
        plat_text_issue("cut off", -1, w, max_lines, s);
#endif
    return n;
}

int ui_wrap(const ui_font *f, const char *s, int w, char out[][UI_LINE], int max_lines)
{
    return ui_wrap_raw(f, tr(s), w, out, max_lines);
}

// Shortens a line so that "..." fits behind it.
static void dots(const ui_font *f, char *line, int w)
{
    size_t n = DM_MIN(fits(f, line, w - 3 * f->adv[place('.')]), (size_t)UI_LINE - 4), cut = n;
    if (line[n])
        while (cut > n / 2 && line[cut] != ' ')
            cut--;
    if (cut > n / 2)
        n = cut;
    while (n && line[n - 1] == ' ')
        n--;
    memcpy(line + n, "...", 4);
}

int ui_wrap_clip_raw(const ui_font *f, const char *s, int w, char out[][UI_LINE], int max_lines)
{
    const char *rest;
    const int n = wrap(f, s, w, out, max_lines, &rest);
    if (*rest && n > 0)
        dots(f, out[n - 1], w);
    return n;
}

int ui_wrap_clip(const ui_font *f, const char *s, int w, char out[][UI_LINE], int max_lines)
{
    return ui_wrap_clip_raw(f, tr(s), w, out, max_lines);
}

int ui_text_fit_raw(int scr, const ui_font *f, int x, int y, int w, uint16_t c, const char *s)
{
    char l[1][UI_LINE];
    return ui_wrap_clip_raw(f, s, w, l, 1) > 0 ? ui_text_raw(scr, f, x, y, c, l[0]) : x;
}

int ui_text_fit(int scr, const ui_font *f, int x, int y, int w, uint16_t c, const char *s)
{
#ifdef DM_SIM
    if (ui_width(f, s) > w) // it is there for the worst case, but the app's own texts should fit
        plat_text_issue("cut off", scr, x, y, tr(s));
#endif
    return ui_text_fit_raw(scr, f, x, y, w, c, tr(s));
}

#define PARA_LINES 16

int ui_para(int scr, const ui_font *f, int x, int y, int w, int max_lines, uint16_t c, const char *s)
{
    static char lines[PARA_LINES][UI_LINE];
    const int n = ui_wrap(f, s, w, lines, DM_MIN(max_lines, PARA_LINES));
    for (int i = 0; i < n; i++, y += f->step)
        ui_text_raw(scr, f, x, y, c, lines[i]);
    return y;
}

int ui_para_center(int scr, const ui_font *f, int cx, int y, int w, int max_lines, uint16_t c, const char *s)
{
    static char lines[PARA_LINES][UI_LINE];
    const int n = ui_wrap(f, s, w, lines, DM_MIN(max_lines, PARA_LINES));
    for (int i = 0; i < n; i++, y += f->step)
        ui_text_raw(scr, f, cx - ui_width_raw(f, lines[i]) / 2, y, c, lines[i]);
    return y;
}

int ui_text_box(int scr, int x, int y, int w, int h, uint16_t c, const char *s)
{
    static char lines[PARA_LINES][UI_LINE];
    const char *rest;
    const int room = DM_MIN((h - font_text.h) / font_text.step + 1, PARA_LINES);
    wrap(&font_text, tr(s), w, lines, room, &rest);
    const ui_font *f = *rest ? &font_small : &font_text;
    return ui_para(scr, f, x, y, w, (h - f->h) / f->step + 1, c, s);
}
