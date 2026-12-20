// DS Medic - tiny 16-bit framebuffer renderer (both screens, 256x192).
// SPDX-License-Identifier: MIT
#ifndef DM_UI_H
#define DM_UI_H

#include <stdbool.h>
#include <stdint.h>

#include "report.h"

#define SCR_W 256
#define SCR_H 192
enum
{
    SCR_TOP = 0,
    SCR_BOT = 1,
};

typedef struct
{
    uint8_t w, h;
    uint8_t first, count; // ASCII range
    uint8_t nextra;       // extra glyphs from 0x80
    uint8_t bpr;          // bytes per row (1 or 2)
    const void *rows;
} ui_font;

typedef struct
{
    uint16_t w, h;
    const uint16_t *px; // BGR555, bit 15 set = opaque, 0 = transparent
} ui_image;

extern const ui_font font_small, font_bold, font_big;
extern const ui_image img_logo, img_badge, img_badge_big;

// Special glyphs in font_small
#define G_CHECK "\x80"
#define G_CROSS "\x81"
#define G_UP "\x82"
#define G_DOWN "\x83"
#define G_LEFT "\x84"
#define G_RIGHT "\x85"
#define G_BULLET "\x86"
#define G_DEGREE "\x87"
#define G_HEART "\x88"
#define G_CURSOR "\x89"
#define G_WARN "\x8A"
#define G_INFO "\x8B"

#define RGB15C(r, g, b) ((uint16_t)(((r) >> 3) | (((g) >> 3) << 5) | (((b) >> 3) << 10) | 0x8000))

// Theme (keep in sync with tools/gen_assets.py)
#define C_BG RGB15C(0x16, 0x0C, 0x13)
#define C_PANEL RGB15C(0x26, 0x16, 0x21)
#define C_PANEL2 RGB15C(0x33, 0x1D, 0x2C)
#define C_HEADER RGB15C(0x2A, 0x14, 0x24)
#define C_LINE RGB15C(0x55, 0x2E, 0x47)
#define C_TEXT RGB15C(0xF4, 0xE8, 0xF0)
#define C_DIM RGB15C(0xA8, 0x8C, 0x9E)
#define C_DIMMER RGB15C(0x70, 0x58, 0x68)
#define C_PINK RGB15C(0xFF, 0x4F, 0xA3)
#define C_PINK_L RGB15C(0xFF, 0xB3, 0xD9)
#define C_PINK_D RGB15C(0xB8, 0x1E, 0x6E)
#define C_SEL RGB15C(0x5A, 0x1F, 0x45)
#define C_PASS RGB15C(0x4C, 0xE0, 0x7A)
#define C_WARN RGB15C(0xFF, 0xC2, 0x3D)
#define C_FAIL RGB15C(0xFF, 0x4D, 0x4D)
#define C_INFO RGB15C(0x6E, 0xC6, 0xFF)
#define C_SKIP RGB15C(0x8A, 0x8A, 0x8A)
#define C_WHITE RGB15C(0xFF, 0xFF, 0xFF)
#define C_BLACK RGB15C(0x00, 0x00, 0x00)

uint16_t *ui_fb(int scr);
void ui_mark(int scr);           // screen changed: present() copies it
bool ui_dirty(int scr);
void ui_clean(int scr);

void ui_clear(int scr, uint16_t c);
void ui_rect(int scr, int x, int y, int w, int h, uint16_t c);
void ui_frame(int scr, int x, int y, int w, int h, uint16_t c);
void ui_round_rect(int scr, int x, int y, int w, int h, uint16_t c);
void ui_hline(int scr, int x, int y, int w, uint16_t c);
void ui_vline(int scr, int x, int y, int h, uint16_t c);
void ui_line(int scr, int x0, int y0, int x1, int y1, uint16_t c);
void ui_pixel(int scr, int x, int y, uint16_t c);
void ui_circle(int scr, int cx, int cy, int r, uint16_t c, bool fill);
void ui_gradient_v(int scr, int x, int y, int w, int h, uint16_t top, uint16_t bottom);
void ui_image_draw(int scr, const ui_image *im, int x, int y);
uint16_t ui_mix(uint16_t a, uint16_t b, int t256); // t=0 -> a, 256 -> b

int ui_text(int scr, const ui_font *f, int x, int y, uint16_t c, const char *s);
int ui_textn(int scr, const ui_font *f, int x, int y, uint16_t c, const char *s, int maxchars);
int ui_textf(int scr, const ui_font *f, int x, int y, uint16_t c, const char *fmt, ...) DM_PRINTF(6, 7);
int ui_text_width(const ui_font *f, const char *s);
void ui_text_center(int scr, const ui_font *f, int cx, int y, uint16_t c, const char *s);
void ui_text_right(int scr, const ui_font *f, int rx, int y, uint16_t c, const char *s);

// Word wrap: splits s into lines of at most cols characters. Returns the
// number of lines written into out (each line NUL terminated, max 63 chars).
int ui_wrap(const char *s, int cols, char out[][64], int max_lines);
// Like ui_wrap, for previews: when the text does not fit, the last line ends in "...".
int ui_wrap_clip(const char *s, int cols, char out[][64], int max_lines);

void ui_bar(int scr, int x, int y, int w, int h, int pct, uint16_t fg, uint16_t bg);
uint16_t ui_status_color(dm_status st);
const char *ui_status_glyph(dm_status st);
// Small coloured status tag ("PASS"/"WARN"...) 26x10 pixels; returns width.
int ui_status_tag(int scr, int x, int y, dm_status st);
uint16_t ui_score_color(int score);

#endif // DM_UI_H
