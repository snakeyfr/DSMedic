// DS Medic - what every screen is made of.
//
//   ui/page.c         the bar at the top, the five tabs, the buttons at the bottom, taps
//   ui/tiles.c        big buttons with an icon
//   ui/list.c         lists that are scrolled with the stylus, and menus
//   ui/facts.c        a result, or any other page to read
//   ui/dialogs.c      messages, questions and QR codes
//   ui/longtext.c     the text of those, which can be scrolled when it is long
//   ui/progress.c     what is shown while something runs
//   ui/keyboard.c     typing a text
//   ui/console_art.c  the drawing of the console
//
// The top screen says where you are and explains; the bottom one is where you
// tap. Its last 28 rows are the tabs, or the buttons of the page.
// SPDX-License-Identifier: MIT
#ifndef DM_PAGE_H
#define DM_PAGE_H

#include "plat.h"
#include "report.h"
#include "ui.h"

// ==== ui/page.c ==================================================================================

#define TOP_Y 22     // the top screen's bar ends here
#define FOOT_Y 164   // the bottom screen's tabs or buttons begin here
#define FOOT_H (SCR_H - FOOT_Y)

// A new page: the background, and on the top screen the bar with its title (NULL: DS Medic), the clock and the
// battery.
void top_page(const char *title);
void bot_page(void);
// Keeps the clock and the battery up to date while a screen waits for the user: call it before plat_frame(). It looks
// once a second at most and draws only when something changed.
void top_refresh(void);

// The five tabs of the start screen
typedef enum
{
    TAB_CHECK,
    TAB_TESTS,
    TAB_FIX,
    TAB_INFO,
    TAB_MORE,
    TAB_COUNT
} page_tab;
void tabs_draw(page_tab open);
int tabs_input(page_tab open); // the tab that was tapped, or reached with L or R. -1: none

// The buttons of a page, from left to right. Each is a key of the console too.
typedef struct
{
    uint32_t key;      // K_A, ...
    const char *label;
    bool main;         // what most people want: in the accent colour
} page_button;
#define BACK_BUTTON { K_B, "Back", false }
void buttons_draw(const page_button *b, int n);
uint32_t buttons_input(const page_button *b, int n); // the key of the one that was pressed or tapped, 0: none

// A button anywhere on the bottom screen. key: its key in small, or NULL.
void button_draw(int x, int y, int w, int h, const char *key, const char *label, bool main);
bool hit(int x, int y, int w, int h);  // the stylus came down inside this box
void wait_release(void);               // until nothing is pressed any more
// "Hold B to stop": call it once per frame. Returns how much of the two seconds is over, in percent.
int held_percent(uint64_t *since, bool held);

// ==== ui/tiles.c =================================================================================

typedef struct
{
    int16_t x, y, w, h;
    ui_icon_id icon;
    const char *label;
    const char *note; // below the label, with the icon at the left. NULL: the icon is above the label
    dm_status mark;   // the icon of a result in the corner, ST_NONE: none
    bool main;        // in the accent colour
    bool off;         // dimmed: not possible now
} ui_tile;
void tiles_draw(const ui_tile *t, int n, int sel);
// Call it after each plat_frame(). Returns the tile that was chosen (A or a tap), or LIST_NONE. The D-pad moves *sel.
int tiles_input(const ui_tile *t, int n, int *sel);

// ==== ui/list.c ==================================================================================

#define LIST_NONE (-1)
typedef struct
{
    const char *label;
    const char *note;  // a smaller line below it, or NULL
    const char *value; // at the right, or NULL
    uint16_t value_color; // 0: as other small text
    ui_icon_id icon;   // at the left, ICO_NONE: none
    uint16_t icon_color;  // 0: the accent
    dm_status mark;    // the icon of a result at the right, ST_NONE: none
    enum { LIST_NO_SWITCH, LIST_OFF, LIST_ON } toggle; // a switch at the right
    bool head;         // a heading between the rows
    bool off;          // dimmed: not possible now
    bool raw;          // label and note are not translated: names of files, networks, people
} list_row;

typedef struct
{
    int n;
    void (*row)(void *ctx, int i, list_row *r); // says what is on row i. *r is empty before
    void *ctx;
    int y, h; // its place on the bottom screen
    int sel;  // the chosen row
    // its own
    int scroll, height;
    int grab_y, grab_scroll, speed;
    bool grabbed, dragging, redraw;
} ui_list;

// A list of n rows between y and y + h, with row sel chosen.
void list_open(ui_list *l, int n, void (*row)(void *ctx, int i, list_row *r), void *ctx, int y, int h, int sel);
void list_update(ui_list *l, int n); // the rows have changed, and there are n now. It stays where it is scrolled to
void list_draw(ui_list *l);  // when something changed
// Call it after each plat_frame(). Returns the row that was chosen (A or a tap), or LIST_NONE.
int list_input(ui_list *l);

// A whole page with a list, for menus: the chosen entry is explained on the top screen. Write down .sec for each: 0 is
// a check too.
typedef struct
{
    const char *label;
    const char *name;  // in full, for the top screen (NULL: as the label)
    const char *note;  // a smaller line below the label
    const char *desc;  // for the top screen
    ui_icon_id icon;
    uint16_t icon_color; // 0: the accent
    int sec;           // the check whose last result is shown, -1: none
    const char *why;   // not NULL: not possible here. Choosing it shows why
    const char *value; // at the right
    int toggle;        // LIST_NO_SWITCH, LIST_OFF, LIST_ON
    bool head;         // a heading
} menu_item;
// Returns the chosen entry, or -1 (B). *sel keeps the chosen row between calls. draw_top(i) draws another top screen
// (NULL: the entry's description).
int menu_pick(const char *title, const menu_item *items, int n, int *sel, void (*draw_top)(int i));
// The same with one more button, which returns MENU_BUTTON.
int menu_pick_ex(const char *title, const menu_item *items, int n, int *sel, void (*draw_top)(int i),
                 const page_button *more);
#define MENU_BUTTON (-2)
// The same on a tab of the start screen, without buttons. LIST_NONE: the user goes to tab *next.
int tab_pick(page_tab open, const char *title, const menu_item *items, int n, int *sel, void (*draw_top)(int i),
             page_tab *next);
// The top screen that explains something: an icon, its name, what it does, and the last result of check sec (-1: none).
void top_describe(const char *title, ui_icon_id icon, const char *name, const char *desc, int sec);

// ==== ui/facts.c =================================================================================

// Shows a section, or several as pages: L and R go through them, or a tap on a page's name. Returns when B is
// pressed. again(i) is called when the user chooses "Run again" (may be NULL).
void view_sections(dm_section *const *secs, int n, int start, void (*again)(int i));
// One more button, on Y: System Info's "Show serials & MAC".
typedef struct
{
    const char *(*label)(void); // NULL: not now
    bool (*press)(int i);       // true: the page has changed
} view_extra;
void view_sections_ex(dm_section *const *secs, int n, int start, void (*again)(int i), const view_extra *extra);
void view_section(dm_section *s, void (*again)(int i));

// ==== ui/longtext.c ==============================================================================

// A text on the bottom screen between y and y + h. When it is longer than that, longtext_input() scrolls it: call it
// once per frame. There is one such text at a time.
void longtext_draw(int y, int h, const char *text);
void longtext_input(void);

// ==== ui/dialogs.c ===============================================================================

void msg_box(const char *title, const char *text);
// The same for the result of a test or a repair, with the headline and its status on the top screen.
void result_box(dm_status st, const char *headline, const char *text);
bool ask_yes_no(const char *title, const char *text, const char *yes, const char *no);
int ask_choice3(const char *title, const char *text, const char *a, const char *y, const char *b); // 0, 1 or -1 (B)
// Any other buttons. Returns the key of the one that was pressed.
uint32_t ask_buttons(const char *title, const char *text, const page_button *b, int n);
// The one question before something experimental: the risk on the top screen, what will happen (text) and the
// button that starts it (go) on the bottom one. strong: "DS Medic is NOT responsible", and only L+R+A starts it.
bool app_warning(bool strong, const char *title, const char *risk, const char *text, const char *go);
// Two buttons, where only L+R+A means yes.
bool app_strong_yes(const char *yes, const char *no);
// A QR code of payload on the top screen, explain (and a dimmer line below) on the bottom one. false: it does not fit
// in a QR code.
#define QR_MAX_VERSION 15 // 77 x 77 dots, which are 2 pixels wide on the screen
#define QR_MAX_BYTES 520  // what fits in it at the lowest error correction (ISO/IEC 18004, table 7)
bool qr_screen(const char *title, const char *payload, const char *explain, const char *below);

// ==== ui/progress.c ==============================================================================

void work_begin(const char *title, const char *what);
// For a repair: warns to keep the power on, cannot be cancelled.
void work_begin_repair(const char *title, const char *what);
void work_begin_net(const char *title, const char *what);  // a download or upload: says so on the top screen
// A check that draws the top screen itself. stop: what B does ("Skip"). draw is called ten times a second (or NULL).
void work_begin_part(const char *title, const char *what, const char *stop, void (*draw)(void));
bool work_tick(int pct, const char *what); // false = cancelled with B
const char *work_what(void);               // what it says now
void work_cancel(void);                    // B was seen somewhere else
bool work_progress_cb(void *ctx, int pct, const char *what);
void work_end(void);
// Many checks in one go: from now on the top screen has the list of them, each with its result once it is done.
// n = 0: that was the last one.
void work_plan(const int *ids, int n);

// ==== ui/keyboard.c ==============================================================================

// On-screen keyboard: edits buf (at most cap-1 characters, 300 at most) with the prompt on the top screen. True on
// Done, false when the user leaves (the text so far stays in buf).
bool kbd_edit(const char *title, const char *prompt, char *buf, size_t cap);

// ==== ui/console_art.c ===========================================================================

// The parts of the drawn console that can have a colour of their own
typedef enum
{
    ART_SCREENS, // the frames of both screens
    ART_TOUCH,   // the lower screen
    ART_BUTTONS,
    ART_SPEAKERS,
    ART_CAMERA,
    ART_LIGHT,   // the power light
    ART_CARD,    // the slot at the side
    ART_PARTS
} art_part;
typedef struct
{
    uint16_t part[ART_PARTS]; // 0: as the console itself
    uint32_t held;            // these buttons are pressed (K_A, ...)
    uint32_t good, bad;       // these work, these do not
} art_look;
typedef struct
{
    int x, y, w, h;
} art_box;
// The user's kind of console, open, w pixels wide. Returns how high it is. upper, lower (or NULL): where its screens
// are, for what is drawn on them.
int art_console(int scr, int x, int y, int w, const art_look *a, art_box *upper, art_box *lower);
// Only its lower half, for the test of the buttons.
int art_lower_half(int scr, int x, int y, int w, const art_look *a, art_box *screen);
art_look art_results(void); // each part in the colour of its last result
// The top screen of the start: the console with its results, its name, and what was found so far.
void top_console(void);
// The same for the results c of a health check. more: a last line, "" when there is none.
void top_results(const char *title, const dm_counts *c, const char *more);

#endif
