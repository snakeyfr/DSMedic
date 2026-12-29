// DS Medic - the two pictures in memory, and the shapes in them.
// SPDX-License-Identifier: MIT
#include "ui.h"
#include "ui_parts.h"

#include <stdlib.h>
#include <string.h>

static uint16_t g_fb[2][SCR_W * SCR_H] __attribute__((aligned(32)));
static struct
{
    int y0, y1; // the lines that changed, y1 is the one after them
} g_changed[2];
ui_box ui_clip_box = { 0, 0, SCR_W, SCR_H };

uint16_t *ui_fb(int scr)
{
    return g_fb[scr & 1];
}

void ui_mark(int scr, int y, int h)
{
    int a = DM_MAX(y, 0), b = DM_MIN(y + h, SCR_H);
    scr &= 1;
    if (a >= b)
        return;
    if (g_changed[scr].y0 >= g_changed[scr].y1)
    {
        g_changed[scr].y0 = a;
        g_changed[scr].y1 = b;
        return;
    }
    g_changed[scr].y0 = DM_MIN(g_changed[scr].y0, a);
    g_changed[scr].y1 = DM_MAX(g_changed[scr].y1, b);
}

bool ui_changed(int scr, int *y0, int *y1)
{
    *y0 = g_changed[scr & 1].y0;
    *y1 = g_changed[scr & 1].y1;
    return *y0 < *y1;
}

void ui_clean(int scr)
{
    g_changed[scr & 1].y0 = g_changed[scr & 1].y1 = 0;
}

void ui_clip(int x, int y, int w, int h)
{
    ui_clip_box = (ui_box){ DM_MAX(x, 0), DM_MAX(y, 0), DM_MIN(x + w, SCR_W), DM_MIN(y + h, SCR_H) };
}

void ui_clip_off(void)
{
    ui_clip_box = (ui_box){ 0, 0, SCR_W, SCR_H };
}

// Cuts a box to what may be drawn on. false: nothing is left.
static bool cut(int *x, int *y, int *w, int *h)
{
    int x1 = DM_MIN(*x + *w, ui_clip_box.x1), y1 = DM_MIN(*y + *h, ui_clip_box.y1);
    *x = DM_MAX(*x, ui_clip_box.x0);
    *y = DM_MAX(*y, ui_clip_box.y0);
    *w = x1 - *x;
    *h = y1 - *y;
    return *w > 0 && *h > 0;
}

// ---------------------------------------------------------------------------
// boxes and lines

static void fill(uint16_t *p, int n, uint16_t c)
{
    if (n > 0 && ((uintptr_t)p & 2))
    {
        *p++ = c;
        n--;
    }
    uint32_t *q = (uint32_t *)(void *)p, two = c | (uint32_t)c << 16;
    for (; n >= 2; n -= 2)
        *q++ = two;
    if (n)
        *(uint16_t *)q = c;
}

void ui_rect(int scr, int x, int y, int w, int h, uint16_t c)
{
    if (!cut(&x, &y, &w, &h))
        return;
    ui_area_filled(scr, x, y, w, h);
    for (int j = 0; j < h; j++)
        fill(g_fb[scr & 1] + (y + j) * SCR_W + x, w, c);
    ui_mark(scr, y, h);
}

void ui_clear(int scr, uint16_t c)
{
    ui_clip_off();
    ui_rect(scr, 0, 0, SCR_W, SCR_H, c);
}

void ui_hline(int scr, int x, int y, int w, uint16_t c)
{
    ui_rect(scr, x, y, w, 1, c);
}

void ui_vline(int scr, int x, int y, int h, uint16_t c)
{
    ui_rect(scr, x, y, 1, h, c);
}

void ui_frame(int scr, int x, int y, int w, int h, uint16_t c)
{
    ui_hline(scr, x, y, w, c);
    ui_hline(scr, x, y + h - 1, w, c);
    ui_vline(scr, x, y, h, c);
    ui_vline(scr, x + w - 1, y, h, c);
}

void ui_pixel(int scr, int x, int y, uint16_t c)
{
    if (x < ui_clip_box.x0 || x >= ui_clip_box.x1 || y < ui_clip_box.y0 || y >= ui_clip_box.y1)
        return;
    g_fb[scr & 1][y * SCR_W + x] = c;
    ui_mark(scr, y, 1);
}

void ui_blend(int scr, int x, int y, uint16_t c, int a16)
{
    if (a16 <= 0 || x < ui_clip_box.x0 || x >= ui_clip_box.x1 || y < ui_clip_box.y0 || y >= ui_clip_box.y1)
        return;
    uint16_t *p = &g_fb[scr & 1][y * SCR_W + x];
    *p = ui_mix(*p, c, a16 * 16);
    ui_mark(scr, y, 1);
}

// Xiaolin Wu's way to draw a line with soft edges: at each step two pixels share it.
void ui_line(int scr, int x0, int y0, int x1, int y1, uint16_t c)
{
    if (x0 == x1 || y0 == y1)
    {
        ui_rect(scr, DM_MIN(x0, x1), DM_MIN(y0, y1), abs(x1 - x0) + 1, abs(y1 - y0) + 1, c);
        return;
    }
    const bool steep = abs(y1 - y0) > abs(x1 - x0);
    int a0 = steep ? y0 : x0, b0 = steep ? x0 : y0, a1 = steep ? y1 : x1, b1 = steep ? x1 : y1;
    if (a0 > a1)
    {
        int t = a0;
        a0 = a1;
        a1 = t;
        t = b0;
        b0 = b1;
        b1 = t;
    }
    const int slope = (b1 - b0) * 65536 / (a1 - a0);
    int b = b0 * 65536;
    for (int a = a0; a <= a1; a++, b += slope)
    {
        const int whole = b >> 16, part = (b >> 12) & 15;
        ui_blend(scr, steep ? whole : a, steep ? a : whole, c, 16 - part);
        ui_blend(scr, steep ? whole + 1 : a, steep ? a : whole + 1, c, part);
    }
}

void ui_gradient_v(int scr, int x, int y, int w, int h, uint16_t top, uint16_t bottom)
{
    for (int j = 0; j < h; j++)
        ui_rect(scr, x, y + j, w, 1, ui_mix(top, bottom, h > 1 ? j * 256 / (h - 1) : 0));
}

// ---------------------------------------------------------------------------
// the background: from C_BG to C_BG2. The screens have only a few steps between them, so neighbouring pixels take turns.

static uint16_t between(uint16_t a, uint16_t b, int t256, int order16)
{
    uint16_t out = 0x8000;
    for (int shift = 0; shift < 15; shift += 5)
    {
        const int ca = (a >> shift) & 31, cb = (b >> shift) & 31;
        out |= (uint16_t)((((ca << 8) + (cb - ca) * t256 + order16 * 16) >> 8) << shift);
    }
    return out;
}

void ui_page_part(int scr, int y, int h)
{
    static const uint8_t k_order[4][4] = { { 0, 8, 2, 10 }, { 12, 4, 14, 6 }, { 3, 11, 1, 9 }, { 15, 7, 13, 5 } };
    int x = 0, w = SCR_W;
    if (!cut(&x, &y, &w, &h))
        return;
    ui_area_filled(scr, x, y, w, h);
    for (int j = y; j < y + h; j++)
    {
        uint16_t four[4];
        for (int i = 0; i < 4; i++)
            four[i] = between(C_BG, C_BG2, j * 256 / SCR_H, k_order[j & 3][i]);
        uint16_t *p = g_fb[scr & 1] + j * SCR_W;
        for (int i = x; i < x + w; i++)
            p[i] = four[i & 3];
    }
    ui_mark(scr, y, h);
}

void ui_page(int scr)
{
    ui_clip_off();
    ui_page_part(scr, 0, SCR_H);
}

// ---------------------------------------------------------------------------
// round shapes

// How much of each pixel of a corner is inside the circle, in 16ths, for each radius that is used: worked out once.
static const uint8_t *corner(int r)
{
    static uint8_t *k_made[UI_ROUND_MAX + 1];
    static uint8_t none[UI_ROUND_MAX * UI_ROUND_MAX];
    if (k_made[r])
        return k_made[r];
    uint8_t *m = malloc((size_t)(r * r));
    if (!m)
    {
        memset(none, 16, sizeof(none)); // no memory: square corners
        return none;
    }
    for (int j = 0; j < r; j++)
        for (int i = 0; i < r; i++)
        {
            int in = 0;
            for (int s = 0; s < 16; s++) // 4 x 4 points in the pixel, in eighths of one
            {
                const int dx = 8 * (r - i) - (2 * (s & 3) + 1), dy = 8 * (r - j) - (2 * (s >> 2) + 1);
                in += dx * dx + dy * dy <= 64 * r * r;
            }
            m[j * r + i] = (uint8_t)in;
        }
    return k_made[r] = m;
}

void ui_round(int scr, int x, int y, int w, int h, int r, uint16_t c)
{
    r = DM_MIN(DM_MIN(r, UI_ROUND_MAX), DM_MIN(w, h) / 2);
    if (r < 1)
    {
        ui_rect(scr, x, y, w, h, c);
        return;
    }
    const uint8_t *m = corner(r);
    for (int j = 0; j < r; j++, m += r)
    {
        int i = 0;
        for (; i < r && m[i] < 16; i++)
        {
            ui_blend(scr, x + i, y + j, c, m[i]);
            ui_blend(scr, x + w - 1 - i, y + j, c, m[i]);
            ui_blend(scr, x + i, y + h - 1 - j, c, m[i]);
            ui_blend(scr, x + w - 1 - i, y + h - 1 - j, c, m[i]);
        }
        ui_rect(scr, x + i, y + j, w - 2 * i, 1, c);
        ui_rect(scr, x + i, y + h - 1 - j, w - 2 * i, 1, c);
    }
    ui_rect(scr, x, y + r, w, h - 2 * r, c);
}

void ui_round_edge(int scr, int x, int y, int w, int h, int r, uint16_t edge, uint16_t fill_color)
{
    ui_round(scr, x, y, w, h, r, edge);
    ui_round(scr, x + 1, y + 1, w - 2, h - 2, r - 1, fill_color);
}

void ui_card(int scr, int x, int y, int w, int h)
{
    if (ui_is_light()) // a hint of a shadow
        ui_round(scr, x, y + 1, w, h, 7, ui_mix(C_BG2, C_LINE, 160));
    ui_round_edge(scr, x, y, w, h, 7, C_LINE, C_PANEL);
}

void ui_disc(int scr, int cx, int cy, int r, uint16_t c)
{
    ui_round(scr, cx - r, cy - r, 2 * r + 1, 2 * r + 1, r, c);
}

static int root(uint32_t v)
{
    uint32_t r = 0;
    for (uint32_t bit = 1u << 15; bit; bit >>= 1)
        if ((r | bit) * (r | bit) <= v)
            r |= bit;
    return (int)r;
}

// The direction of each hundredth of a turn, clockwise from the top: its sine and cosine, times 127.
static void turn(int pct, int *sin127, int *cos127)
{
    static const uint8_t k_sin[26] = { 0,  8,  16, 24, 32, 39, 47, 54,  61,  68,  75,  81,  87,
                                       93, 98, 103, 107, 111, 115, 118, 121, 123, 125, 126, 127, 127 };
    const int part = pct % 25, quarter = pct / 25 % 4;
    const int a = k_sin[part], b = k_sin[25 - part];
    static const int8_t k_s[4] = { 1, 1, -1, -1 }, k_c[4] = { 1, -1, -1, 1 };
    *sin127 = k_s[quarter] * (quarter & 1 ? b : a);
    *cos127 = k_c[quarter] * (quarter & 1 ? a : b);
}

void ui_ring(int scr, int cx, int cy, int r, int thick, int pct, uint16_t fg, uint16_t bg)
{
    int es, ec;
    pct = DM_CLAMP(pct, 0, 100);
    turn(pct % 100, &es, &ec);
    for (int dy = -r - 1; dy <= r + 1; dy++)
        for (int dx = -r - 1; dx <= r + 1; dx++)
        {
            const int d2 = dx * dx + dy * dy;
            if (d2 > (r + 1) * (r + 1) || (r > thick && d2 < (r - thick - 1) * (r - thick - 1)))
                continue;
            const int d16 = root((uint32_t)d2 * 256);
            const int a = DM_MIN(DM_CLAMP(r * 16 + 8 - d16, 0, 16), DM_CLAMP(d16 - (r - thick) * 16 + 8, 0, 16));
            // on the way from the top to the end, clockwise? The end points to (es, -ec)
            const bool before = -dx * ec - dy * es >= 0;
            const bool on = pct >= 100 || (pct > 0 && (pct <= 50 ? dx >= 0 && before : dx >= 0 || before));
            ui_blend(scr, cx + dx, cy + dy, on ? fg : bg, a);
        }
}

void ui_circle(int scr, int cx, int cy, int r, uint16_t c)
{
    ui_ring(scr, cx, cy, r, 1, 100, c, c);
}

void ui_bar(int scr, int x, int y, int w, int h, int pct, uint16_t fg, uint16_t bg)
{
    pct = DM_CLAMP(pct, 0, 100);
    ui_round(scr, x, y, w, h, h / 2, bg);
    const int on = pct ? DM_MAX(w * pct / 100, h) : 0; // never shorter than its round ends
    if (on)
        ui_round(scr, x, y, on, h, h / 2, fg);
}
