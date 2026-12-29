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

void ui_badge(int scr, int x, int y, int size)
{
    const int arm = DM_MAX(size * 24 / 100, 2) | (size & 1), far = size * 17 / 100; // as wide an arm as it can be in the middle
    ui_round(scr, x, y, size, size, size / 4, C_ACC);
    ui_round(scr, x + (size - arm) / 2, y + far, arm, size - 2 * far, arm / 4, C_ON_ACC);
    ui_round(scr, x + far, y + (size - arm) / 2, size - 2 * far, arm, arm / 4, C_ON_ACC);
}

void ui_logo(int scr, int cx, int y)
{
    const int x = cx - ui_name.w / 2;
    ui_text_begins(scr, x, y, "");
    // the same shape twice, each time only one of the words may be seen
    ui_clip(x, y, ui_name.split, ui_name.h);
    ui_draw_shape(scr, x, y, ui_name.w, ui_name.h, ui_name.px, C_TEXT);
    ui_clip(x + ui_name.split, y, ui_name.w, ui_name.h);
    ui_draw_shape(scr, x, y, ui_name.w, ui_name.h, ui_name.px, ui_is_light() ? C_ACC : C_ACC_L);
    ui_clip_off();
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
