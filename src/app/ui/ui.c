// DS Medic - framebuffer renderer.
// SPDX-License-Identifier: MIT
#include "ui.h"
#include "lang.h"

#ifdef DM_SIM
#include "plat.h"
#endif

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// Back buffers live in main RAM; the platform layer copies dirty ones to
// VRAM once per frame (DS) or saves them as images (host simulator).
static uint16_t g_fb[2][SCR_W * SCR_H] __attribute__((aligned(32)));
static bool g_dirty[2];

#ifdef DM_SIM
// Which text drew each pixel (0: none), to find texts drawn over each other:
// the scenario runner flags them.
#define OWNERS 4096
static uint16_t g_owner[2][SCR_W * SCR_H];
static struct
{
    int16_t x, y;
    char s[64];
} g_owners[OWNERS];
static uint16_t g_text_id;
static bool g_overlap;

static void own_text(int x, int y, const char *s)
{
    g_text_id = (uint16_t)(g_text_id % (OWNERS - 1) + 1);
    g_owners[g_text_id].x = (int16_t)x;
    g_owners[g_text_id].y = (int16_t)y;
    snprintf(g_owners[g_text_id].s, sizeof(g_owners[0].s), "%s", s);
    g_overlap = false;
}

static void own_pixel(int scr, int x, int y)
{
    uint16_t *o = &g_owner[scr & 1][y * SCR_W + x], t = g_text_id;
    if (*o && *o != t &&
        (g_owners[*o].x != g_owners[t].x || g_owners[*o].y != g_owners[t].y || strcmp(g_owners[*o].s, g_owners[t].s)))
        g_overlap = true;
    *o = t;
}
#endif

// ---------------------------------------------------------------------------
// theme

static const uint16_t k_base_pal[P_COUNT] = {
    [P_BG] = RGB15C(0x16, 0x0C, 0x13),     [P_PANEL] = RGB15C(0x26, 0x16, 0x21),
    [P_PANEL2] = RGB15C(0x33, 0x1D, 0x2C), [P_HEADER] = RGB15C(0x2A, 0x14, 0x24),
    [P_LINE] = RGB15C(0x55, 0x2E, 0x47),   [P_TEXT] = RGB15C(0xF4, 0xE8, 0xF0),
    [P_DIM] = RGB15C(0xA8, 0x8C, 0x9E),    [P_DIMMER] = RGB15C(0x70, 0x58, 0x68),
    [P_ACC] = RGB15C(0xFF, 0x4F, 0xA3),    [P_ACC_L] = RGB15C(0xFF, 0xB3, 0xD9),
    [P_ACC_D] = RGB15C(0xB8, 0x1E, 0x6E),  [P_SEL] = RGB15C(0x5A, 0x1F, 0x45),
};
uint16_t ui_pal[P_COUNT] = {
    [P_BG] = RGB15C(0x16, 0x0C, 0x13),     [P_PANEL] = RGB15C(0x26, 0x16, 0x21),
    [P_PANEL2] = RGB15C(0x33, 0x1D, 0x2C), [P_HEADER] = RGB15C(0x2A, 0x14, 0x24),
    [P_LINE] = RGB15C(0x55, 0x2E, 0x47),   [P_TEXT] = RGB15C(0xF4, 0xE8, 0xF0),
    [P_DIM] = RGB15C(0xA8, 0x8C, 0x9E),    [P_DIMMER] = RGB15C(0x70, 0x58, 0x68),
    [P_ACC] = RGB15C(0xFF, 0x4F, 0xA3),    [P_ACC_L] = RGB15C(0xFF, 0xB3, 0xD9),
    [P_ACC_D] = RGB15C(0xB8, 0x1E, 0x6E),  [P_SEL] = RGB15C(0x5A, 0x1F, 0x45),
};

// The images drawn in the theme colour, recoloured copies (NULL = as built).
static const ui_image *const k_themed_imgs[] = { &img_logo, &img_badge, &img_badge_big };
static uint16_t *g_themed_px[3];
static bool g_themed;

// Hue in 1/256ths of a 60 degree sector (0..1535), integer HSV.
static uint16_t recolor(uint16_t c, int dh, int sat_pct)
{
    int r = c & 31, g = (c >> 5) & 31, b = (c >> 10) & 31;
    r = (r << 3) | (r >> 2);
    g = (g << 3) | (g >> 2);
    b = (b << 3) | (b >> 2);
    int mx = r > g ? (r > b ? r : b) : (g > b ? g : b);
    int mn = r < g ? (r < b ? r : b) : (g < b ? g : b);
    int d = mx - mn;
    if (d == 0 || mx == 0)
        return c; // grey: no hue to turn
    int h;
    if (mx == r)
        h = (g - b) * 256 / d;
    else if (mx == g)
        h = 512 + (b - r) * 256 / d;
    else
        h = 1024 + (r - g) * 256 / d;
    h = ((h + dh) % 1536 + 1536) % 1536;
    int sv = d * 255 / mx * sat_pct / 100;
    if (sv > 255)
        sv = 255;
    int v = mx, region = h / 256, rem = h % 256;
    int p = v * (255 - sv) / 255;
    int q = v * (255 - sv * rem / 256) / 255;
    int t = v * (255 - sv * (255 - rem) / 256) / 255;
    switch (region)
    {
    case 0: r = v, g = t, b = p; break;
    case 1: r = q, g = v, b = p; break;
    case 2: r = p, g = v, b = t; break;
    case 3: r = p, g = q, b = v; break;
    case 4: r = t, g = p, b = v; break;
    default: r = v, g = p, b = q; break;
    }
    return (uint16_t)((c & 0x8000) | (r >> 3) | ((g >> 3) << 5) | ((b >> 3) << 10));
}

static int hue_delta(int hue_deg)
{
    int deg = ((hue_deg - UI_BASE_HUE) % 360 + 360) % 360;
    return deg * 1536 / 360;
}

uint16_t ui_hue_color(uint16_t c, int hue_deg, int sat_pct)
{
    return recolor(c, hue_delta(hue_deg), sat_pct);
}

void ui_theme(int hue_deg, int sat_pct, int accent_deg)
{
    int dh = hue_delta(hue_deg), da = hue_delta(accent_deg);
    bool same = dh == 0 && da == 0 && sat_pct == 100;
    for (int i = 0; i < P_COUNT; i++)
    {
        bool accent = i == P_ACC || i == P_ACC_L || i == P_ACC_D;
        ui_pal[i] = same ? k_base_pal[i] : recolor(k_base_pal[i], accent ? da : dh, sat_pct);
    }
    g_themed = !same;
    if (same)
        return;
    for (int k = 0; k < 3; k++)
    {
        const ui_image *im = k_themed_imgs[k];
        size_t n = (size_t)im->w * im->h;
        if (!g_themed_px[k])
            g_themed_px[k] = malloc(n * sizeof(uint16_t));
        if (!g_themed_px[k])
        {
            g_themed = false; // out of memory: the images keep their colour
            return;
        }
        for (size_t i = 0; i < n; i++)
            g_themed_px[k][i] = (im->px[i] & 0x8000) ? recolor(im->px[i], da, sat_pct) : 0;
    }
}

static const uint16_t *image_px(const ui_image *im)
{
    if (g_themed)
        for (int k = 0; k < 3; k++)
            if (im == k_themed_imgs[k] && g_themed_px[k])
                return g_themed_px[k];
    return im->px;
}

uint16_t *ui_fb(int scr)
{
    return g_fb[scr & 1];
}
void ui_mark(int scr)
{
    g_dirty[scr & 1] = true;
}
bool ui_dirty(int scr)
{
    return g_dirty[scr & 1];
}
void ui_clean(int scr)
{
    g_dirty[scr & 1] = false;
}

static inline bool clip(int *x, int *y, int *w, int *h)
{
    if (*x < 0)
    {
        *w += *x;
        *x = 0;
    }
    if (*y < 0)
    {
        *h += *y;
        *y = 0;
    }
    if (*x + *w > SCR_W)
        *w = SCR_W - *x;
    if (*y + *h > SCR_H)
        *h = SCR_H - *y;
    return *w > 0 && *h > 0;
}

void ui_clear(int scr, uint16_t c)
{
    uint32_t v = c | ((uint32_t)c << 16);
    uint32_t *p = (uint32_t *)g_fb[scr & 1];
    for (int i = 0; i < SCR_W * SCR_H / 2; i++)
        p[i] = v;
    ui_mark(scr);
#ifdef DM_SIM
    memset(g_owner[scr & 1], 0, sizeof(g_owner[0]));
    plat_screen_cleared(scr & 1);
#endif
}

void ui_rect(int scr, int x, int y, int w, int h, uint16_t c)
{
    if (!clip(&x, &y, &w, &h))
        return;
#ifdef DM_SIM
    for (int j = y; j < y + h; j++)
        memset(&g_owner[scr & 1][j * SCR_W + x], 0, (size_t)w * sizeof(uint16_t));
    plat_area_filled(scr & 1, x, y, w, h);
#endif
    uint16_t *fb = g_fb[scr & 1];
    for (int j = 0; j < h; j++)
    {
        uint16_t *p = fb + (y + j) * SCR_W + x;
        for (int i = 0; i < w; i++)
            p[i] = c;
    }
    ui_mark(scr);
}

void ui_pixel(int scr, int x, int y, uint16_t c)
{
    if ((unsigned)x < SCR_W && (unsigned)y < SCR_H)
    {
        g_fb[scr & 1][y * SCR_W + x] = c;
        ui_mark(scr);
    }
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

void ui_round_rect(int scr, int x, int y, int w, int h, uint16_t c)
{
    if (w < 4 || h < 4)
    {
        ui_rect(scr, x, y, w, h, c);
        return;
    }
    ui_rect(scr, x + 2, y, w - 4, 1, c);
    ui_rect(scr, x + 1, y + 1, w - 2, 1, c);
    ui_rect(scr, x, y + 2, w, h - 4, c);
    ui_rect(scr, x + 1, y + h - 2, w - 2, 1, c);
    ui_rect(scr, x + 2, y + h - 1, w - 4, 1, c);
}

void ui_line(int scr, int x0, int y0, int x1, int y1, uint16_t c)
{
    int dx = abs(x1 - x0), sx = x0 < x1 ? 1 : -1;
    int dy = -abs(y1 - y0), sy = y0 < y1 ? 1 : -1;
    int err = dx + dy;
    for (int guard = 0; guard < 2048; guard++)
    {
        ui_pixel(scr, x0, y0, c);
        if (x0 == x1 && y0 == y1)
            break;
        int e2 = 2 * err;
        if (e2 >= dy)
        {
            err += dy;
            x0 += sx;
        }
        if (e2 <= dx)
        {
            err += dx;
            y0 += sy;
        }
    }
}

void ui_circle(int scr, int cx, int cy, int r, uint16_t c, bool fill)
{
    int x = r, y = 0, err = 1 - r;
    while (x >= y)
    {
        if (fill)
        {
            ui_hline(scr, cx - x, cy + y, 2 * x + 1, c);
            ui_hline(scr, cx - x, cy - y, 2 * x + 1, c);
            ui_hline(scr, cx - y, cy + x, 2 * y + 1, c);
            ui_hline(scr, cx - y, cy - x, 2 * y + 1, c);
        }
        else
        {
            ui_pixel(scr, cx + x, cy + y, c);
            ui_pixel(scr, cx - x, cy + y, c);
            ui_pixel(scr, cx + x, cy - y, c);
            ui_pixel(scr, cx - x, cy - y, c);
            ui_pixel(scr, cx + y, cy + x, c);
            ui_pixel(scr, cx - y, cy + x, c);
            ui_pixel(scr, cx + y, cy - x, c);
            ui_pixel(scr, cx - y, cy - x, c);
        }
        y++;
        if (err < 0)
            err += 2 * y + 1;
        else
        {
            x--;
            err += 2 * (y - x) + 1;
        }
    }
}

uint16_t ui_mix(uint16_t a, uint16_t b, int t)
{
    if (t <= 0)
        return a;
    if (t >= 256)
        return b;
    int ar = a & 31, ag = (a >> 5) & 31, ab = (a >> 10) & 31;
    int br = b & 31, bg = (b >> 5) & 31, bb = (b >> 10) & 31;
    int r = ar + (((br - ar) * t) >> 8);
    int g = ag + (((bg - ag) * t) >> 8);
    int bl = ab + (((bb - ab) * t) >> 8);
    return (uint16_t)(r | (g << 5) | (bl << 10) | 0x8000);
}

void ui_gradient_v(int scr, int x, int y, int w, int h, uint16_t top, uint16_t bottom)
{
    for (int j = 0; j < h; j++)
        ui_rect(scr, x, y + j, w, 1, ui_mix(top, bottom, h > 1 ? j * 256 / (h - 1) : 0));
}

void ui_image_draw(int scr, const ui_image *im, int x, int y)
{
    uint16_t *fb = g_fb[scr & 1];
    for (int j = 0; j < im->h; j++)
    {
        int yy = y + j;
        if ((unsigned)yy >= SCR_H)
            continue;
        const uint16_t *src = image_px(im) + j * im->w;
        for (int i = 0; i < im->w; i++)
        {
            int xx = x + i;
            if ((unsigned)xx < SCR_W && (src[i] & 0x8000))
                fb[yy * SCR_W + xx] = src[i];
        }
    }
    ui_mark(scr);
}

static uint32_t glyph_row(const ui_font *f, unsigned ch, int row)
{
    int idx;
    if (ch >= f->first && ch < (unsigned)(f->first + f->count))
        idx = (int)ch - f->first;
    else if (ch >= 0x80 && ch < 0x80u + f->nextra)
        idx = f->count + (int)(ch - 0x80);
    else if (ch >= 0xA0)
        idx = f->count + f->nextra + (int)(ch - 0xA0);
    else
        idx = '?' - f->first;
    if (f->bpr == 1)
        return ((const uint8_t *)f->rows)[idx * f->h + row];
    return ((const uint16_t *)f->rows)[idx * f->h + row];
}

static void draw_glyph(int scr, const ui_font *f, int x, int y, uint16_t c, unsigned ch)
{
    if (x >= SCR_W || y >= SCR_H || x + f->w <= 0 || y + f->h <= 0)
        return;
    uint16_t *fb = g_fb[scr & 1];
    for (int r = 0; r < f->h; r++)
    {
        int yy = y + r;
        if ((unsigned)yy >= SCR_H)
            continue;
        uint32_t bits = glyph_row(f, ch, r);
        if (!bits)
            continue;
        for (int i = 0; i < f->w; i++)
        {
            if (bits & (1u << (f->w - 1 - i)))
            {
                int xx = x + i;
                if ((unsigned)xx < SCR_W)
                {
                    fb[yy * SCR_W + xx] = c;
#ifdef DM_SIM
                    own_pixel(scr, xx, yy);
#endif
                }
            }
        }
    }
}

int ui_textn(int scr, const ui_font *f, int x, int y, uint16_t c, const char *s, int maxchars)
{
    int x0 = x;
#ifdef DM_SIM
    const char *s0 = s;
    int y0 = y;
    bool clipped = false;
    own_text(x, y, s);
#endif
    for (int n = 0; *s && (maxchars < 0 || n < maxchars); s++, n++)
    {
        unsigned ch = (unsigned char)*s;
        if (ch == '\n')
        {
            y += f->h;
            x = x0;
            continue;
        }
#ifdef DM_SIM
        if (ch != ' ' && (x < 0 || x + f->w > SCR_W || y < 0 || y + f->h > SCR_H))
            clipped = true;
        if ((ch < f->first || ch >= (unsigned)(f->first + f->count)) && (ch < 0x80 || ch >= 0x80u + f->nextra) &&
            ch < 0xA0)
            plat_text_issue("missing glyph", scr, x, y, s0);
#endif
        draw_glyph(scr, f, x, y, c, ch);
        x += f->w;
    }
#ifdef DM_SIM
    if (clipped)
        plat_text_issue("clipped", scr, x0, y0, s0);
    if (g_overlap)
        plat_text_issue("overlap", scr, x0, y0, s0);
    plat_text_drawn(scr & 1, x0, y0, s0, maxchars);
#endif
    ui_mark(scr);
    return x;
}

int ui_text(int scr, const ui_font *f, int x, int y, uint16_t c, const char *s)
{
    return ui_textn(scr, f, x, y, c, tr(s), -1);
}

int ui_textf(int scr, const ui_font *f, int x, int y, uint16_t c, const char *fmt, ...)
{
    char buf[256];
    va_list ap;
    va_start(ap, fmt);
    vsay(buf, sizeof(buf), fmt, ap);
    va_end(ap);
    return ui_textn(scr, f, x, y, c, buf, -1);
}

int ui_text_width(const ui_font *f, const char *s)
{
    return (int)strlen(tr(s)) * f->w;
}

void ui_text_center(int scr, const ui_font *f, int cx, int y, uint16_t c, const char *s)
{
    s = tr(s);
    ui_textn(scr, f, cx - (int)strlen(s) * f->w / 2, y, c, s, -1);
}

void ui_text_inside(int scr, const ui_font *f, int x, int w, int y, uint16_t c, const char *s)
{
#ifdef DM_SIM
    if (ui_text_width(f, s) > w - 2)
        plat_text_issue("wider than its button", scr, x, y, tr(s));
#endif
    ui_text_center(scr, f, x + w / 2, y, c, s);
}

void ui_text_right(int scr, const ui_font *f, int rx, int y, uint16_t c, const char *s)
{
    s = tr(s);
    ui_textn(scr, f, rx - (int)strlen(s) * f->w, y, c, s, -1);
}

// Splits s into lines of at most cols characters, at spaces and at '\n'.
// *rest: the text that did not fit in max_lines lines ("" when all fitted).
static int wrap_lines(const char *s, int cols, char out[][64], int max_lines, const char **rest)
{
    if (cols > 63)
        cols = 63;
    if (cols < 1)
        cols = 1;
    int n = 0;
    while (*s && n < max_lines)
    {
        // hard line breaks
        const char *nl = strchr(s, '\n');
        int len = nl ? (int)(nl - s) : (int)strlen(s);
        if (len <= cols)
        {
            memcpy(out[n], s, (size_t)len);
            out[n][len] = 0;
            n++;
            s += len;
            if (*s == '\n')
                s++;
            continue;
        }
        int cut = cols;
        while (cut > 0 && s[cut] != ' ')
            cut--;
        if (cut <= cols / 3)
            cut = cols; // no good break: hard split
        memcpy(out[n], s, (size_t)cut);
        out[n][cut] = 0;
        n++;
        s += cut;
        while (*s == ' ')
            s++;
    }
    while (*s == ' ' || *s == '\n')
        s++;
    *rest = s;
    return n;
}

int ui_wrap(const char *s, int cols, char out[][64], int max_lines)
{
    const char *rest;
    s = tr(s);
    int n = wrap_lines(s, cols, out, max_lines, &rest);
#ifdef DM_SIM
    if (*rest) // text that does not fit its box is lost: the scenario runner flags it
        plat_text_issue("cut off", -1, cols, max_lines, s);
#endif
    return n;
}

int ui_wrap_clip(const char *s, int cols, char out[][64], int max_lines)
{
    return ui_wrap_typed(tr(s), cols, out, max_lines);
}

int ui_wrap_typed(const char *s, int cols, char out[][64], int max_lines)
{
    const char *rest;
    int n = wrap_lines(s, cols, out, max_lines, &rest);
    if (*rest && n > 0)
    {
        int room = (cols > 63 ? 63 : cols) - 3;
        if (room < 0)
            room = 0;
        char *l = out[n - 1];
        int len = (int)strlen(l);
        if (len > room)
        {
            int cut = room;
            while (cut > room / 2 && l[cut] != ' ')
                cut--;
            len = cut > room / 2 ? cut : room;
        }
        while (len > 0 && l[len - 1] == ' ')
            len--;
        memcpy(l + len, "...", 4);
    }
    return n;
}

int ui_text_fit(int scr, const ui_font *f, int x, int y, uint16_t c, const char *s, int cols)
{
    char l[1][64];
    return ui_wrap_clip(s, cols, l, 1) > 0 ? ui_textn(scr, f, x, y, c, l[0], -1) : x;
}

void ui_bar(int scr, int x, int y, int w, int h, int pct, uint16_t fg, uint16_t bg)
{
    pct = DM_CLAMP(pct, 0, 100);
    ui_rect(scr, x, y, w, h, bg);
    int fw = (w - 2) * pct / 100;
    if (fw > 0)
        ui_rect(scr, x + 1, y + 1, fw, h - 2, fg);
}

uint16_t ui_status_color(dm_status st)
{
    switch (st)
    {
        case ST_PASS:
            return C_PASS;
        case ST_WARN:
            return C_WARN;
        case ST_FAIL:
            return C_FAIL;
        case ST_INFO:
            return C_INFO;
        case ST_SKIP:
            return C_SKIP;
        default:
            return C_TEXT;
    }
}

const char *ui_status_glyph(dm_status st)
{
    switch (st)
    {
        case ST_PASS:
            return G_CHECK;
        case ST_WARN:
            return G_WARN;
        case ST_FAIL:
            return G_CROSS;
        case ST_INFO:
            return G_INFO;
        case ST_SKIP:
            return "-";
        default:
            return " ";
    }
}

int ui_status_tag(int scr, int x, int y, dm_status st)
{
    const char *t = dm_status_tag(st);
    uint16_t c = ui_status_color(st);
    int w = 26;
    ui_round_rect(scr, x, y, w, 10, ui_mix(C_BG, c, 70));
    ui_text_center(scr, &font_small, x + w / 2, y, c, t);
    return w;
}
