// DS Medic - drawing on the two screens (256x192 pixels each).
//
// Everything is drawn into two pictures in memory; the hardware layer copies
// what changed to the screens once per frame. Shapes and letters have soft
// edges: a pixel at the edge is mixed with what is behind it.
//
//   ui/look.c   the colours           ui/text.c   letters, words and lines
//   ui/draw.c   shapes                ui/icons.c  icons, marks and the logo
//
// The parts that screens are made of (lists, buttons, dialogs) are in ui/page.h.
// SPDX-License-Identifier: MIT
#ifndef DM_UI_H
#define DM_UI_H

#include <stdbool.h>
#include <stdint.h>

#include "gen/icon_ids.h"
#include "report.h"

#define SCR_W 256
#define SCR_H 192
enum
{
    SCR_TOP = 0,
    SCR_BOT = 1,
};

// ---- colours (look.c) ---------------------------------------------------------------------------

#define RGB15C(r, g, b) ((uint16_t)(((r) >> 3) | (((g) >> 3) << 5) | (((b) >> 3) << 10) | 0x8000))

// The colours of the look in use: ui_look() changes them.
enum
{
    P_BG,     // behind everything
    P_BG2,    // the same at the bottom of the screen
    P_PANEL,  // cards
    P_PANEL2, // buttons, and what lies in a card
    P_LINE,   // thin lines and edges
    P_BAR,    // the bar at the top
    P_ON_BAR, // text on it
    P_TEXT,
    P_DIM,
    P_DIMMER,
    P_ACC,    // the accent: the main button, the tab that is open
    P_ACC_L,  // the accent for texts and icons
    P_ACC_D,  // a darker accent
    P_ON_ACC, // text on the accent
    P_SEL,    // the chosen row
    P_ON_SEL, // text on it
    P_PASS,
    P_WARN,
    P_FAIL,
    P_INFO,
    P_SKIP,
    P_COUNT
};
extern uint16_t ui_pal[P_COUNT];
#define C_BG (ui_pal[P_BG])
#define C_BG2 (ui_pal[P_BG2])
#define C_PANEL (ui_pal[P_PANEL])
#define C_PANEL2 (ui_pal[P_PANEL2])
#define C_LINE (ui_pal[P_LINE])
#define C_BAR (ui_pal[P_BAR])
#define C_ON_BAR (ui_pal[P_ON_BAR])
#define C_TEXT (ui_pal[P_TEXT])
#define C_DIM (ui_pal[P_DIM])
#define C_DIMMER (ui_pal[P_DIMMER])
#define C_ACC (ui_pal[P_ACC])
#define C_ACC_L (ui_pal[P_ACC_L])
#define C_ACC_D (ui_pal[P_ACC_D])
#define C_ON_ACC (ui_pal[P_ON_ACC])
#define C_SEL (ui_pal[P_SEL])
#define C_ON_SEL (ui_pal[P_ON_SEL])
#define C_PASS (ui_pal[P_PASS])
#define C_WARN (ui_pal[P_WARN])
#define C_FAIL (ui_pal[P_FAIL])
#define C_INFO (ui_pal[P_INFO])
#define C_SKIP (ui_pal[P_SKIP])
// the same in every look: test pictures, QR codes
#define C_WHITE RGB15C(0xFF, 0xFF, 0xFF)
#define C_BLACK RGB15C(0x00, 0x00, 0x00)

typedef enum
{
    BASE_OCEAN, // as it is: the numbers below don't count
    BASE_LIGHT,
    BASE_DARK,
} ui_base;
// A light or a dark look in any colour. hue: 0 to 359 degrees (152 is mint). strength: how strong the colour is, in
// percent. accent: the hue of the accent.
void ui_look(ui_base from_look, int hue, int strength, int accent);
bool ui_is_light(void);
uint16_t ui_mix(uint16_t a, uint16_t b, int t256); // 0: a, 256: b

// ---- the two pictures (draw.c) ------------------------------------------------------------------

uint16_t *ui_fb(int scr);
void ui_mark(int scr, int y, int h);          // these lines have changed
bool ui_changed(int scr, int *y0, int *y1);   // the lines to copy: from y0 to before y1
void ui_clean(int scr);                       // they are copied
// Nothing is drawn outside this rectangle until ui_clip_off(). For lists that scroll.
void ui_clip(int x, int y, int w, int h);
void ui_clip_off(void);

// ---- shapes (draw.c) ----------------------------------------------------------------------------

void ui_clear(int scr, uint16_t c);
void ui_page(int scr);                        // the look's background
void ui_page_part(int scr, int y, int h);     // some lines of it
void ui_rect(int scr, int x, int y, int w, int h, uint16_t c);
void ui_frame(int scr, int x, int y, int w, int h, uint16_t c);
void ui_hline(int scr, int x, int y, int w, uint16_t c);
void ui_vline(int scr, int x, int y, int h, uint16_t c);
void ui_line(int scr, int x0, int y0, int x1, int y1, uint16_t c);
void ui_pixel(int scr, int x, int y, uint16_t c);
void ui_gradient_v(int scr, int x, int y, int w, int h, uint16_t top, uint16_t bottom);
#define UI_ROUND_MAX 24
void ui_round(int scr, int x, int y, int w, int h, int r, uint16_t c); // with round corners of radius r
void ui_round_edge(int scr, int x, int y, int w, int h, int r, uint16_t edge, uint16_t fill);
void ui_card(int scr, int x, int y, int w, int h); // what most things stand on
void ui_disc(int scr, int cx, int cy, int r, uint16_t c);
void ui_circle(int scr, int cx, int cy, int r, uint16_t c);
// A ring of which pct percent are filled, clockwise from the top.
void ui_ring(int scr, int cx, int cy, int r, int thick, int pct, uint16_t fg, uint16_t bg);
void ui_bar(int scr, int x, int y, int w, int h, int pct, uint16_t fg, uint16_t bg);
// Mixes one pixel with c: a16 of 16 parts.
void ui_blend(int scr, int x, int y, uint16_t c, int a16);

// ---- letters (text.c) ---------------------------------------------------------------------------

typedef struct
{
    int8_t x, y;   // from the pen, and from the top of the line
    uint8_t w, h;
    uint16_t px;   // where its pixels begin
} ui_glyph;

typedef struct
{
    uint8_t h;    // rows that a line of text needs
    uint8_t base; // the row below the letters that stand on the line
    uint8_t caps; // how high a capital letter is
    uint8_t step; // from one line to the next
    const uint8_t *adv; // how far each letter moves the pen
    const ui_glyph *glyph;
    const uint8_t *px;  // 4 bits for each pixel
} ui_font;

extern const ui_font font_small, font_text, font_bold, font_big;
extern const ui_font font_huge; // only digits and . : , % / -

// Signs in the fonts
#define G_CHECK "\x80"
#define G_CROSS "\x81"
#define G_UP "\x82"
#define G_DOWN "\x83"
#define G_LEFT "\x84"
#define G_RIGHT "\x85"
#define G_BULLET "\x86"
#define G_DEGREE "\x87"
#define G_HEART "\x88"
#define G_NEXT "\x89"
#define G_WARN "\x8A"
#define G_INFO "\x8B"

// All of these draw the text in the console's language (lang.h), except those with "raw": what people typed and names
// of networks and files go there. y is the top of the line. They return where the pen is afterwards.
int ui_text(int scr, const ui_font *f, int x, int y, uint16_t c, const char *s);
int ui_text_raw(int scr, const ui_font *f, int x, int y, uint16_t c, const char *s);
int ui_textf(int scr, const ui_font *f, int x, int y, uint16_t c, const char *fmt, ...) DM_PRINTF(6, 7);
void ui_text_center(int scr, const ui_font *f, int cx, int y, uint16_t c, const char *s);
void ui_text_right(int scr, const ui_font *f, int right, int y, uint16_t c, const char *s);
// In the middle of a box. The simulator reports text that is wider than it.
void ui_text_inside(int scr, const ui_font *f, int x, int y, int w, int h, uint16_t c, const char *s);
// In at most w pixels: a longer text ends in "...".
int ui_text_fit(int scr, const ui_font *f, int x, int y, int w, uint16_t c, const char *s);
int ui_text_fit_raw(int scr, const ui_font *f, int x, int y, int w, uint16_t c, const char *s);
int ui_width(const ui_font *f, const char *s);
int ui_width_raw(const ui_font *f, const char *s);
// The y at which capital letters stand in the middle of the rows y to y + h.
int ui_middle(const ui_font *f, int y, int h);

// Splits s into lines of at most w pixels, at spaces and at '\n'. Returns the number of lines.
#define UI_LINE 96
int ui_wrap(const ui_font *f, const char *s, int w, char out[][UI_LINE], int max_lines);
int ui_wrap_raw(const ui_font *f, const char *s, int w, char out[][UI_LINE], int max_lines);
// The same for previews: when the text does not fit, the last line ends in "...".
int ui_wrap_clip(const ui_font *f, const char *s, int w, char out[][UI_LINE], int max_lines);
int ui_wrap_clip_raw(const ui_font *f, const char *s, int w, char out[][UI_LINE], int max_lines);
// Draws a text in lines. Returns the y below the last one.
int ui_para(int scr, const ui_font *f, int x, int y, int w, int max_lines, uint16_t c, const char *s);
int ui_para_center(int scr, const ui_font *f, int cx, int y, int w, int max_lines, uint16_t c, const char *s);
// A longer text in a box: in font_text, or in font_small when it needs more room. Returns the y below it.
int ui_text_box(int scr, int x, int y, int w, int h, uint16_t c, const char *s);

// ---- icons and marks (icons.c) ------------------------------------------------------------------

typedef struct
{
    uint8_t size;
    const ui_glyph *icon;
} ui_icon_set;
enum
{
    UI_SMALL,  // 12 pixels
    UI_NORMAL, // 16
    UI_BIG,    // 24
    UI_ICON_SIZES
};
extern const ui_icon_set ui_icons[UI_ICON_SIZES];
extern const uint8_t *const ui_icon_px;
typedef struct
{
    uint16_t w, h;
    uint16_t at; // of the name: where the second word begins. Of a part of the sign: how far down it is
    const uint8_t *px;
} ui_shape;
extern const ui_shape ui_sign_square, ui_sign_cross, ui_sign_beat; // the logo's sign, 64 pixels wide
extern const ui_shape ui_name, ui_below_name;                      // "DS Medic", "SYSTEM DIAGNOSTIC"

void ui_icon(int scr, ui_icon_id id, int size, int x, int y, uint16_t c); // size: UI_SMALL ...
void ui_logo(int scr, int y);                                             // the sign and the name, 107 pixels high
// The look of a result: its colour, its icon, and a tag with a word in it ("Good").
uint16_t ui_status_color(dm_status st);
ui_icon_id ui_status_icon(dm_status st);
const char *ui_status_sign(dm_status st); // for a line of text
int ui_tag(int scr, int right, int y, uint16_t c, const char *word); // ends at right; returns where it begins
// A key of the console as it looks on it: "A", "START". Returns the x after it.
int ui_key(int scr, int x, int y, const char *key, uint16_t bg, uint16_t fg);
int ui_key_width(const char *key);

#endif // DM_UI_H
