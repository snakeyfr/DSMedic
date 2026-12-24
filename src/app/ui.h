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
    uint8_t nextra;       // extra glyphs from 0x80; the 96 of Latin-1 from 0xA0 follow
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
extern const ui_image img_logo_light, img_badge_light, img_badge_big_light;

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

// The colours of the look in use: ui_theme() and ui_theme_light() change them.
enum
{
    P_BG,
    P_PANEL,
    P_PANEL2,
    P_HEADER,
    P_LINE,
    P_TEXT,
    P_DIM,
    P_DIMMER,
    P_ACC,   // accent: titles, buttons, the logo colour
    P_ACC_L, // accent for texts and icons
    P_ACC_D, // dark accent
    P_SEL,   // selected row
    P_HUES,  // the ones above turn with the theme's hue, the ones below stay
    P_ON_SEL = P_HUES, // text on a selected row
    P_ON_ACC,          // text on the accent colour
    P_PASS,
    P_WARN,
    P_FAIL,
    P_INFO,
    P_SKIP,
    P_COUNT
};
extern uint16_t ui_pal[P_COUNT];
#define C_BG (ui_pal[P_BG])
#define C_PANEL (ui_pal[P_PANEL])
#define C_PANEL2 (ui_pal[P_PANEL2])
#define C_HEADER (ui_pal[P_HEADER])
#define C_LINE (ui_pal[P_LINE])
#define C_TEXT (ui_pal[P_TEXT])
#define C_DIM (ui_pal[P_DIM])
#define C_DIMMER (ui_pal[P_DIMMER])
#define C_ACC (ui_pal[P_ACC])
#define C_ACC_L (ui_pal[P_ACC_L])
#define C_ACC_D (ui_pal[P_ACC_D])
#define C_SEL (ui_pal[P_SEL])
#define C_ON_SEL (ui_pal[P_ON_SEL])
#define C_ON_ACC (ui_pal[P_ON_ACC])
#define C_PASS (ui_pal[P_PASS])
#define C_WARN (ui_pal[P_WARN])
#define C_FAIL (ui_pal[P_FAIL])
#define C_INFO (ui_pal[P_INFO])
#define C_SKIP (ui_pal[P_SKIP])
// The dark look in any colour: hue in degrees (pink, 331, is how it is built),
// saturation in percent (100 = as built). accent_deg: the hue of the accent
// colours and the logo.
void ui_theme(int hue_deg, int sat_pct, int accent_deg);
// The light look: white and mint green.
void ui_theme_light(void);
// A colour with its hue turned to hue_deg (for previews).
uint16_t ui_hue_color(uint16_t c, int hue_deg, int sat_pct);
#define UI_BASE_HUE 331

// the same in every look: test pictures, QR codes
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
void ui_box(int scr, int x, int y, int w, int h, uint16_t edge, uint16_t fill); // with round corners and a thin edge
void ui_hline(int scr, int x, int y, int w, uint16_t c);
void ui_vline(int scr, int x, int y, int h, uint16_t c);
void ui_line(int scr, int x0, int y0, int x1, int y1, uint16_t c);
void ui_pixel(int scr, int x, int y, uint16_t c);
void ui_circle(int scr, int cx, int cy, int r, uint16_t c, bool fill);
void ui_gradient_v(int scr, int x, int y, int w, int h, uint16_t top, uint16_t bottom);
void ui_image_draw(int scr, const ui_image *im, int x, int y);
uint16_t ui_mix(uint16_t a, uint16_t b, int t256); // t=0 -> a, 256 -> b

// The icons of the tiles (icons.c), UI_ICON pixels wide and high. bg: the
// colour behind it, for the parts of it that are darker.
#define UI_ICON 16
typedef enum
{
    ICO_HEART, // Quick Health Check
    ICO_BATTERY,
    ICO_TESTS,
    ICO_WRENCH, // Repair Mode
    ICO_DOWNLOAD,
    ICO_CONSOLE,
    ICO_REPORT,
    ICO_UPDATE,
    ICO_GEAR,
    ICO_ABOUT,
    ICO_SPEECH, // Feedback
    ICO_DOTS,   // More
    ICO_EXIT,
    ICO_NAND,
    ICO_SD,
    ICO_CHIP, // the firmware
    ICO_POWER,
    ICO_CLOCK,
    ICO_MEMORY,
    ICO_TOUCH,
    ICO_BUTTONS,
    ICO_DISPLAY,
    ICO_AUDIO,
    ICO_CAMERA,
    ICO_WIFI,
    ICO_SETUP,
    ICO_MORE,
    ICO_COUNT
} ui_icon_id;
void ui_icon(int scr, ui_icon_id id, int x, int y, uint16_t c, uint16_t bg);

int ui_text(int scr, const ui_font *f, int x, int y, uint16_t c, const char *s);
int ui_textn(int scr, const ui_font *f, int x, int y, uint16_t c, const char *s, int maxchars);
int ui_textf(int scr, const ui_font *f, int x, int y, uint16_t c, const char *fmt, ...) DM_PRINTF(6, 7);
int ui_text_width(const ui_font *f, const char *s);
void ui_text_center(int scr, const ui_font *f, int cx, int y, uint16_t c, const char *s);
// The same between x and x + w, for a button. The simulator reports text that is wider than that.
void ui_text_inside(int scr, const ui_font *f, int x, int w, int y, uint16_t c, const char *s);
void ui_text_right(int scr, const ui_font *f, int rx, int y, uint16_t c, const char *s);

// All of these draw the text in the console's language (lang.h), except
// ui_textn: what people typed and names of networks and files go there.

// Word wrap: splits s into lines of at most cols characters. Returns the
// number of lines written into out (each line NUL terminated, max 63 chars).
int ui_wrap(const char *s, int cols, char out[][64], int max_lines);
// Like ui_wrap, for previews: when the text does not fit, the last line ends in "...".
int ui_wrap_clip(const char *s, int cols, char out[][64], int max_lines);
// The same for what people typed: it is not translated.
int ui_wrap_typed(const char *s, int cols, char out[][64], int max_lines);
// One line of at most cols characters: a longer text ends in "...".
int ui_text_fit(int scr, const ui_font *f, int x, int y, uint16_t c, const char *s, int cols);

void ui_bar(int scr, int x, int y, int w, int h, int pct, uint16_t fg, uint16_t bg);
uint16_t ui_status_color(dm_status st);
const char *ui_status_glyph(dm_status st);
// Small coloured status tag ("PASS"/"WARN"...) 26x10 pixels; returns width.
int ui_status_tag(int scr, int x, int y, dm_status st);

#endif // DM_UI_H
