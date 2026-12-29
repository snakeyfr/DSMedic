// DS Medic - draws the user's console: open, seen from the front. A sketch with
// the parts where they are on the real one, so that a result, or a button that
// is pressed, can be shown at its place.
//
// The sizes are Nintendo's: 148.7 x 84.7 mm for the first DS, 133 x 73.9 for
// the DS Lite, 137 x 74.9 for the DSi, 161 x 91.4 for the DSi XL, 134 x 74 for
// the 3DS. The places of the buttons were measured on photos.
// SPDX-License-Identifier: MIT
#include "app.h"
#include "lang.h"
#include "plain.h"

#include <stdio.h>
#include <string.h>

// Everything in 256ths of the console's width. Places are the middle of a part, from the corner of its half.
typedef struct
{
    uint8_t half;       // how deep each half is
    uint8_t corner;
    uint8_t up_w, up_h, up_y;    // the upper screen (in the middle)
    uint8_t low_w, low_h, low_y; // the lower one
    uint8_t pad_x, pad_y, abxy_y; // the D-pad, and the four buttons at the other side
    uint8_t start_x, start_y, select_x, select_y;
    uint8_t speaker_x, speaker_y;
    uint8_t light_x;    // the light, on the hinge
    bool slots;         // the speakers are slots, not round holes
    bool camera;        // it has one at the hinge
    bool slide_pad;     // a 3DS
} shape;

static const shape k_ds = { .half = 146, .corner = 14, .up_w = 107, .up_h = 80, .up_y = 34, .low_w = 107, .low_h = 80,
                            .low_y = 30, .pad_x = 34, .pad_y = 62, .abxy_y = 66, .start_x = 230, .start_y = 28,
                            .select_x = 210, .select_y = 28, .speaker_x = 34, .speaker_y = 74, .light_x = 222 };
static const shape k_lite = { .half = 142, .corner = 18, .up_w = 120, .up_h = 90, .up_y = 24, .low_w = 120, .low_h = 90,
                              .low_y = 20, .pad_x = 33, .pad_y = 56, .abxy_y = 56, .start_x = 210, .start_y = 100,
                              .select_x = 210, .select_y = 116, .speaker_x = 33, .speaker_y = 70, .light_x = 232 };
static const shape k_dsi = { .half = 140, .corner = 16, .up_w = 121, .up_h = 91, .up_y = 24, .low_w = 121, .low_h = 91,
                             .low_y = 20, .pad_x = 33, .pad_y = 52, .abxy_y = 52, .start_x = 212, .start_y = 98,
                             .select_x = 212, .select_y = 114, .speaker_x = 33, .speaker_y = 70, .light_x = 22,
                             .slots = true, .camera = true };
static const shape k_xl = { .half = 145, .corner = 16, .up_w = 135, .up_h = 101, .up_y = 20, .low_w = 135, .low_h = 101,
                            .low_y = 18, .pad_x = 30, .pad_y = 52, .abxy_y = 52, .start_x = 215, .start_y = 98,
                            .select_x = 215, .select_y = 114, .speaker_x = 30, .speaker_y = 70, .light_x = 22,
                            .slots = true, .camera = true };
static const shape k_3ds = { .half = 141, .corner = 12, .up_w = 147, .up_h = 88, .up_y = 24, .low_w = 117, .low_h = 88,
                             .low_y = 14, .pad_x = 36, .pad_y = 90, .abxy_y = 46, .start_x = 168, .start_y = 120,
                             .select_x = 90, .select_y = 120, .speaker_x = 27, .speaker_y = 70, .light_x = 236,
                             .slots = true, .camera = true, .slide_pad = true };

static const shape *my_shape(void)
{
    if (A.con.is_3ds)
        return &k_3ds;
    switch (A.con.model)
    {
        case DM_MODEL_DS_LITE:
        case DM_MODEL_IQUE_LITE:
            return &k_lite;
        case DM_MODEL_DSI:
        case DM_MODEL_DSI_FAMILY:
            return strstr(A.con.name, "XL") || strstr(A.con.name, "LL") ? &k_xl : &k_dsi;
        case DM_MODEL_3DS:
            return &k_3ds;
        default:
            return &k_ds;
    }
}

// The pen: where a half begins, and how wide the console is drawn.
typedef struct
{
    int scr, x, y, w;
    const art_look *a;
    uint16_t body, edge, part; // the case, its edge, and a part without a colour of its own
} pen;

static int size(const pen *p, int units)
{
    return DM_MAX((units * p->w + 128) / 256, 1);
}

static uint16_t color_of(const pen *p, art_part part)
{
    return p->a && p->a->part[part] ? p->a->part[part] : p->part;
}

static uint16_t key_color(const pen *p, uint32_t key)
{
    if (p->a && (p->a->held & key))
        return C_ACC;
    if (p->a && (p->a->bad & key))
        return C_WARN;
    if (p->a && (p->a->good & key))
        return C_PASS;
    return color_of(p, ART_BUTTONS);
}

static void screen_draw(const pen *p, const shape *s, bool upper, art_box *out)
{
    const int w = size(p, upper ? s->up_w : s->low_w), h = size(p, upper ? s->up_h : s->low_h);
    const int x = p->x + (p->w - w) / 2, y = p->y + size(p, upper ? s->up_y : s->low_y);
    const uint16_t c = p->a ? p->a->part[upper || !p->a->part[ART_TOUCH] ? ART_SCREENS : ART_TOUCH] : 0;
    const int edge = c ? 3 : 2;
    ui_round(p->scr, x - edge, y - edge, w + 2 * edge, h + 2 * edge, 4, c ? c : RGB15C(0x28, 0x30, 0x30));
    ui_gradient_v(p->scr, x, y, w, h, ui_mix(C_ACC, C_WHITE, 30), C_ACC_D);
    *out = (art_box){ x, y, w, h };
}

static void speaker_draw(const pen *p, const shape *s, int x)
{
    const uint16_t c = color_of(p, ART_SPEAKERS);
    const int cx = p->x + size(p, x), cy = p->y + size(p, s->speaker_y), gap = DM_MAX(size(p, 9), 3);
    if (s->slots)
    {
        const int w = size(p, 20), h = DM_MAX(size(p, 5), 2);
        for (int i = -1; i <= 1; i += 2)
            ui_round(p->scr, cx - w / 2, cy + i * gap / 2 - h / 2, w, h, h / 2, c);
        return;
    }
    const int r = DM_MAX(size(p, 5), 2);
    for (int j = -1; j <= 1; j++)
        for (int i = 0; i < 2; i++)
            ui_round(p->scr, cx + i * gap - gap / 2 - r / 2, cy + j * gap - r / 2, r, r, r / 2, c);
}

static void pad_draw(const pen *p, const shape *s)
{
    static const struct
    {
        int8_t dx, dy;
        uint32_t key;
    } k_arms[] = { { 0, -1, K_UP }, { 0, 1, K_DOWN }, { -1, 0, K_LEFT }, { 1, 0, K_RIGHT } };
    const int cx = p->x + size(p, s->pad_x), cy = p->y + size(p, s->pad_y);
    const int arm = size(p, 12) | 1, len = size(p, 19);
    for (unsigned i = 0; i < DM_ARRAY_LEN(k_arms); i++)
    {
        const int dx = k_arms[i].dx, dy = k_arms[i].dy;
        const int w = dx ? len : arm, h = dy ? len : arm;
        const int x = dx > 0 ? cx : dx < 0 ? cx - len + 1 : cx - arm / 2;
        const int y = dy > 0 ? cy : dy < 0 ? cy - len + 1 : cy - arm / 2;
        ui_round(p->scr, x, y, w, h, arm / 4, key_color(p, k_arms[i].key));
    }
    ui_rect(p->scr, cx - arm / 2, cy - arm / 2, arm, arm, color_of(p, ART_BUTTONS));
}

static void letter_buttons(const pen *p, const shape *s)
{
    static const struct
    {
        int8_t dx, dy;
        uint32_t key;
        const char *name;
    } k_four[] = { { 0, -1, K_X, "X" }, { 0, 1, K_B, "B" }, { -1, 0, K_Y, "Y" }, { 1, 0, K_A, "A" } };
    const int cx = p->x + p->w - size(p, s->pad_x), cy = p->y + size(p, s->abxy_y);
    const int gap = size(p, 15), r = DM_MAX(size(p, 8), 2);
    for (unsigned i = 0; i < DM_ARRAY_LEN(k_four); i++)
    {
        const int x = cx + k_four[i].dx * gap, y = cy + k_four[i].dy * gap;
        const bool held = p->a && (p->a->held & k_four[i].key);
        ui_disc(p->scr, x, y, r, key_color(p, k_four[i].key));
        if (r >= 7)
            ui_text_raw(p->scr, &font_small, x - ui_width_raw(&font_small, k_four[i].name) / 2 + 1,
                        ui_middle(&font_small, y - r, 2 * r + 1), held ? C_ON_ACC : p->body, k_four[i].name);
    }
}

static void lower_half(const pen *p, const shape *s, art_box *screen)
{
    const int h = size(p, s->half);
    // the shoulder buttons look out at the top, the card at the side
    const int lw = size(p, 34), lh = size(p, 10);
    ui_round(p->scr, p->x + size(p, 6), p->y - lh / 2, lw, lh * 2, lh / 2, key_color(p, K_L));
    ui_round(p->scr, p->x + p->w - size(p, 6) - lw, p->y - lh / 2, lw, lh * 2, lh / 2, key_color(p, K_R));
    if (p->a && p->a->part[ART_CARD])
        ui_round(p->scr, p->x + p->w - 4, p->y + h / 2, 8, size(p, 26), 2, p->a->part[ART_CARD]);
    ui_round_edge(p->scr, p->x, p->y, p->w, h, size(p, s->corner), p->edge, p->body);
    screen_draw(p, s, false, screen);
    pad_draw(p, s);
    letter_buttons(p, s);
    if (s->slide_pad)
        ui_disc(p->scr, p->x + size(p, s->pad_x), p->y + size(p, 42), size(p, 14), p->part);
    const int r = DM_MAX(size(p, 5), 1);
    ui_disc(p->scr, p->x + size(p, s->start_x), p->y + size(p, s->start_y), r, key_color(p, K_START));
    ui_disc(p->scr, p->x + size(p, s->select_x), p->y + size(p, s->select_y), r, key_color(p, K_SELECT));
}

static void hinge_draw(const pen *p, const shape *s, int y, int h)
{
    ui_round(p->scr, p->x + size(p, 14), y, p->w - 2 * size(p, 14), h, 2, ui_mix(p->body, p->edge, 150));
    const int r = DM_MAX(h / 2 - 2, 1), cy = y + h / 2;
    if (s->camera)
    {
        ui_disc(p->scr, p->x + p->w / 2, cy, r + 1, color_of(p, ART_CAMERA));
        ui_disc(p->scr, p->x + p->w / 2, cy, r - 1, RGB15C(0x20, 0x28, 0x28));
    }
    const uint16_t light = p->a && p->a->part[ART_LIGHT] ? p->a->part[ART_LIGHT] : RGB15C(0x48, 0xD8, 0x60);
    ui_disc(p->scr, p->x + size(p, s->light_x), cy, DM_MAX(r - 1, 1), light);
}

static pen pen_at(int scr, int x, int y, int w, const art_look *a)
{
    const bool light = ui_is_light();
    return (pen){ .scr = scr, .x = x, .y = y, .w = w, .a = a,
                  .body = light ? C_PANEL : ui_mix(C_PANEL2, C_WHITE, 24),
                  .edge = light ? ui_mix(C_LINE, C_DIMMER, 90) : ui_mix(C_LINE, C_WHITE, 40),
                  .part = light ? ui_mix(C_PANEL, C_DIMMER, 150) : ui_mix(C_DIMMER, C_PANEL2, 60) };
}

#define HINGE 9 // in 256ths of the width: how far the halves are apart

int art_console(int scr, int x, int y, int w, const art_look *a, art_box *upper, art_box *lower)
{
    const shape *s = my_shape();
    pen p = pen_at(scr, x, y, w, a);
    art_box box;
    const int half = size(&p, s->half), hinge = DM_MAX(size(&p, HINGE), 4);
    ui_round_edge(scr, x, y, w, half, size(&p, s->corner), p.edge, p.body);
    screen_draw(&p, s, true, upper ? upper : &box);
    speaker_draw(&p, s, s->speaker_x);
    speaker_draw(&p, s, 256 - s->speaker_x);
    p.y = y + half + hinge;
    lower_half(&p, s, lower ? lower : &box);
    hinge_draw(&p, s, y + half - 2, hinge + 4);
    return 2 * half + hinge;
}

int art_lower_half(int scr, int x, int y, int w, const art_look *a, art_box *screen)
{
    const shape *s = my_shape();
    pen p = pen_at(scr, x, y, w, a);
    lower_half(&p, s, screen);
    return size(&p, s->half);
}

// ---------------------------------------------------------------------------
// with the results

static uint16_t result_color(uint32_t secs)
{
    const int sec = app_worst(secs);
    return sec < 0 || A.sec[sec].status == ST_SKIP ? 0 : ui_status_color(A.sec[sec].status);
}

art_look art_results(void)
{
    return (art_look){ .part = {
                           [ART_SCREENS] = result_color(SEC_BIT(SEC_DISPLAY)),
                           [ART_TOUCH] = result_color(SEC_BIT(SEC_TOUCH)),
                           [ART_BUTTONS] = result_color(SEC_BIT(SEC_INPUT)),
                           [ART_SPEAKERS] = result_color(SEC_BIT(SEC_AUDIO)),
                           [ART_CAMERA] = result_color(SEC_BIT(SEC_CAMERA)),
                           [ART_LIGHT] = result_color(SEC_BIT(SEC_POWER)),
                           [ART_CARD] = result_color(SEC_BIT(SEC_STORAGE) | SEC_BIT(SEC_SPEED)),
                       } };
}

// The parts that are inside, each in the colour of its last result.
static void inside_draw(int x, int y)
{
    static const struct
    {
        uint8_t icon, sec;
        bool dsi; // only in DSi mode
    } k_parts[] = {
        { ICO_NAND, SEC_NAND, true },      { ICO_SD, SEC_STORAGE, false }, { ICO_BATTERY, SEC_POWER, false },
        { ICO_CLOCK, SEC_CLOCK, false },   { ICO_MEMORY, SEC_MEMORY, false }, { ICO_FIRMWARE, SEC_FIRMWARE, false },
        { ICO_WIFI, SEC_WIFI, false },     { ICO_CARDSLOT, SEC_SLOTS, false },
    };
    int n = 0;
    for (unsigned i = 0; i < DM_ARRAY_LEN(k_parts); i++)
    {
        if (k_parts[i].dsi && !app_dsi())
            continue;
        const dm_section *s = &A.sec[k_parts[i].sec];
        const uint16_t c = s->ran ? ui_status_color(s->status) : C_DIMMER;
        const int px = x + n % 4 * 29, py = y + n / 4 * 27;
        ui_round(SCR_TOP, px, py, 24, 23, 6, s->ran ? ui_mix(C_PANEL, c, ui_is_light() ? 34 : 60) : C_PANEL2);
        ui_icon(SCR_TOP, k_parts[i].icon, UI_NORMAL, px + 4, py + 4, c);
        n++;
    }
}

#define TEXT_X 134
#define TEXT_W (SCR_W - TEXT_X - 8)

static void colored_console(const char *title)
{
    const art_look a = art_results();
    top_page(title);
    art_console(SCR_TOP, 10, 32, 112, &a, NULL, NULL);
}

void top_results(const char *title, const dm_counts *c, const char *more)
{
    enum { X = TEXT_X, W = TEXT_W };
    char line[96], below[96];
    colored_console(title);
    ui_card(SCR_TOP, X - 4, 28, W + 8, 98);
    dm_plain_result(c, A.quick_stopped, line, sizeof(line));
    int y = ui_para(SCR_TOP, &font_bold, X + 3, 32, W - 6, 3, counts_color(c), line);
    phrase(line, sizeof(line), "%d {1?part|parts} checked", c->good + c->look + c->bad);
    ui_text(SCR_TOP, &font_small, X + 3, y + 1, C_DIM, line);
    dm_strlcpy(below, more, sizeof(below));
    char *colon = strstr(below, ": "); // "Repair Mode:" gets a line of its own
    if (colon)
        colon[1] = '\n';
    ui_para(SCR_TOP, &font_small, X + 3, 98, W - 6, 2, C_ACC_L, below);
    inside_draw(X, 132);
}

void top_console(void)
{
    enum { X = TEXT_X, W = TEXT_W };
    char line[80];
    colored_console(NULL);
    const char *name = A.con.name[0] ? A.con.name : "Nintendo DS";
    int y = ui_para(SCR_TOP, &font_bold, X, 28, W, 2, C_TEXT, name);
    phrase(line, sizeof(line), "%s mode", A.hw.dsi_mode ? "DSi" : "DS");
    ui_text(SCR_TOP, &font_small, X, y, C_DIM, line);
    ui_text(SCR_TOP, &font_small, X, y + 12, C_DIM, DM_EDITION_NAME);
    y += 30;

    const dm_counts c = app_counts();
    const int n = c.good + c.look + c.bad;
    ui_card(SCR_TOP, X - 4, y, W + 8, 46);
    if (n)
    {
        dm_plain_result(&c, false, line, sizeof(line));
        y = ui_para(SCR_TOP, &font_bold, X + 3, y + 3, W - 6, 2, counts_color(&c), line);
        phrase(line, sizeof(line), "%d {1?part|parts} checked", n);
        ui_text(SCR_TOP, &font_small, X + 3, y, C_DIM, line);
    }
    else
    {
        ui_text(SCR_TOP, &font_bold, X + 3, y + 4, C_TEXT, "Not checked yet");
        ui_para(SCR_TOP, &font_small, X + 3, y + 19, W - 6, 2, C_DIM, "Start with the check below");
    }
    inside_draw(X, 132);
}
