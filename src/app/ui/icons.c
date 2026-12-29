// DS Medic - icons, the marks of a result, the keys of the console and the logo.
// SPDX-License-Identifier: MIT
#include "lang.h"
#include "ui_parts.h"

#include <string.h>

void ui_icon(int scr, ui_icon_id id, int size, int x, int y, uint16_t c)
{
    if (id < 0 || id >= ICO_COUNT)
        return;
    const ui_glyph *g = &ui_icons[size].icon[id];
    ui_text_begins(scr, x, y, "");
    ui_draw_shape(scr, x + g->x, y + g->y, g->w, g->h, ui_icon_px + g->px, c);
}

// The logo is green with every colour theme (make_sign() in tools/gen_assets.py has the same colours).
static void name_draw(int scr, int y)
{
    const bool light = ui_is_light();
    const int x = (SCR_W - ui_name.w) / 2;
    ui_text_begins(scr, x, y, "");
    // the same shape twice, each time only one of the words may be seen
    ui_clip(x, y, ui_name.at, ui_name.h);
    ui_draw_shape(scr, x, y, ui_name.w, ui_name.h, ui_name.px, light ? RGB15C(0x05, 0x5E, 0x3D) : RGB15C(0xBF, 0xE6, 0xD4));
    ui_clip(x + ui_name.at, y, ui_name.w, ui_name.h);
    ui_draw_shape(scr, x, y, ui_name.w, ui_name.h, ui_name.px, light ? RGB15C(0x08, 0x86, 0x56) : RGB15C(0x4C, 0xC4, 0x90));
    ui_clip_off();
    ui_draw_shape(scr, (SCR_W - ui_below_name.w) / 2, y + ui_name.h + 6, ui_below_name.w, ui_below_name.h, ui_below_name.px,
                  C_DIM);
}

void ui_logo(int scr, int y)
{
    const struct
    {
        const ui_shape *part;
        uint16_t colour;
    } k_sign[] = { { &ui_sign_square, RGB15C(0x08, 0x86, 0x56) }, { &ui_sign_cross, RGB15C(0xFF, 0xFF, 0xFF) },
                   { &ui_sign_beat, RGB15C(0xBF, 0xE6, 0xD4) } };
    for (int i = 0; i < (int)DM_ARRAY_LEN(k_sign); i++)
    {
        const ui_shape *s = k_sign[i].part;
        ui_draw_shape(scr, (SCR_W - s->w) / 2, y + s->at, s->w, s->h, s->px, k_sign[i].colour);
    }
    name_draw(scr, y + 72);
}

// ---------------------------------------------------------------------------
// results

uint16_t ui_status_color(dm_status st)
{
    static const uint8_t k_color[] = { [ST_NONE] = P_TEXT, [ST_INFO] = P_INFO, [ST_PASS] = P_PASS,
                                       [ST_WARN] = P_WARN, [ST_FAIL] = P_FAIL, [ST_SKIP] = P_SKIP };
    return ui_pal[st < DM_ARRAY_LEN(k_color) ? k_color[st] : P_TEXT];
}

ui_icon_id ui_status_icon(dm_status st)
{
    switch (st)
    {
        case ST_PASS:
            return ICO_OK;
        case ST_WARN:
            return ICO_WARNING;
        case ST_FAIL:
            return ICO_FAILED;
        case ST_INFO:
            return ICO_INFO;
        case ST_SKIP:
            return ICO_SKIPPED;
        default:
            return ICO_NONE;
    }
}

const char *ui_status_sign(dm_status st)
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

#define TAG_H 13

int ui_tag(int scr, int right, int y, uint16_t c, const char *word)
{
    const int w = ui_width(&font_small, word) + 10, x = right - w;
    ui_round(scr, x, y, w, TAG_H, TAG_H / 2, ui_mix(C_PANEL, c, ui_is_light() ? 34 : 60));
    ui_text(scr, &font_small, x + 5, ui_middle(&font_small, y, TAG_H), c, word);
    return x;
}

// ---------------------------------------------------------------------------
// keys

#define KEY_H 13

int ui_key_width(const char *key)
{
    return DM_MAX(ui_width_raw(&font_small, key) + 6, KEY_H);
}

int ui_key(int scr, int x, int y, const char *key, uint16_t bg, uint16_t fg)
{
    const int w = ui_key_width(key);
    ui_round(scr, x, y, w, KEY_H, KEY_H / 2, bg);
    ui_text_raw(scr, &font_small, x + (w - ui_width_raw(&font_small, key) + 1) / 2, ui_middle(&font_small, y, KEY_H), fg,
                key);
    return x + w;
}
