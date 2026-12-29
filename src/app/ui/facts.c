// DS Medic - a page of facts: the result of a check, or anything else to read.
// The facts are on the bottom screen, where the stylus moves them. The top one
// says how it went, and how it was checked.
// SPDX-License-Identifier: MIT
#include "app.h"
#include "catalog.h"
#include "lang.h"
#include "plain.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define LEFT 9
#define RIGHT (SCR_W - 13)
#define MARK_W 17  // a result's icon, and the space after it
#define STRIP_H 21 // the name of the page and two arrows, when there are several
#define VALUE_X 92 // a value that does not fit beside its name goes below it, from here on

static struct
{
    dm_section *s;
    int marks;      // room for the icons, 0 when no line has one
    int y, h;       // its place on the screen
    int height, scroll, speed;
    int grab_y, grab_scroll;
    bool grabbed;
    char again[12]; // when "Run again" was last used on this page, "" = not yet
} F;

// ---------------------------------------------------------------------------
// one fact

static int text_lines(const ui_font *f, int x, int y, int w, uint16_t c, const char *s, bool draw)
{
    static char lines[16][UI_LINE];
    const int n = ui_wrap_raw(f, s, w, lines, DM_ARRAY_LEN(lines));
    for (int i = 0; draw && i < n; i++)
        ui_text_raw(SCR_BOT, f, x, y + i * f->step, c, lines[i]);
    return DM_MAX(n, 1) * f->step;
}

// A name and its value: beside each other when there is room, else the value goes below.
static int key_value(const dm_line *l, const char *text, int keylen, int y, bool draw)
{
    char key[64];
    const char *value = text + keylen;
    snprintf(key, sizeof(key), "%.*s", DM_MIN(keylen, 63), text);
    value += *value == ':';
    while (*value == ' ')
        value++;
    const int x = LEFT + F.marks;
    const uint16_t c = l->status == ST_WARN || l->status == ST_FAIL ? ui_status_color((dm_status)l->status) : C_TEXT;
    const int kw = ui_width_raw(&font_text, key), vw = ui_width_raw(&font_text, value);
    if (draw)
        ui_text_raw(SCR_BOT, &font_text, x, y, C_DIM, key);
    if (kw + vw + 10 <= RIGHT - x)
    {
        if (draw)
            ui_text_raw(SCR_BOT, &font_text, RIGHT - vw, y, c, value);
        return font_text.step;
    }
    const int vx = DM_MAX(x + kw + 10, VALUE_X);
    if (vx <= 128) // a column of its own
        return text_lines(&font_text, vx, y, RIGHT - vx, c, value, draw);
    return font_text.step + text_lines(&font_text, x + 12, y + font_text.step, RIGHT - x - 12, c, value, draw);
}

static int bar_line(const dm_line *l, const char *text, int y, bool draw)
{
    const int x = LEFT + F.marks, h = text_lines(&font_text, x, y, RIGHT - x, C_TEXT, text, draw);
    if (draw)
    {
        char p[8];
        snprintf(p, sizeof(p), "%d%%", l->bar);
        ui_bar(SCR_BOT, x, y + h + 2, RIGHT - x - 34, 7, l->bar, C_ACC, C_PANEL2);
        ui_text_raw(SCR_BOT, &font_small, RIGHT - ui_width_raw(&font_small, p), y + h, C_ACC_L, p);
    }
    return h + 12;
}

// Draws line i of the section with its top at y, or only measures it. Returns its height.
static int fact(int i, int y, bool draw)
{
    const dm_line *l = &F.s->lines[i];
    const int x = LEFT + F.marks;
    int keylen;
    const char *text = dm_line_shown(l, &keylen);
    if (l->kind == LN_HEAD)
    {
        if (draw)
        {
            ui_rect(SCR_BOT, 0, y, SCR_W, 19, C_PANEL2);
            ui_text_raw(SCR_BOT, &font_bold, LEFT, y + 2, C_ACC_L, text);
        }
        return 20;
    }
    if (l->kind == LN_NOTE)
        return text_lines(&font_small, x, y, RIGHT - x, C_DIM, text, draw) + 3;
    const bool ruled = i && F.s->lines[i - 1].kind != LN_HEAD;
    if (draw && ruled)
        ui_hline(SCR_BOT, x, y, RIGHT - x, ui_mix(C_PANEL, C_LINE, 120));
    y += 3;
    if (draw && l->status != ST_NONE)
        ui_icon(SCR_BOT, ui_status_icon((dm_status)l->status), UI_SMALL, LEFT, y + 1,
                ui_status_color((dm_status)l->status));
    const int h = l->kind == LN_KV    ? key_value(l, text, keylen, y, draw)
                  : l->kind == LN_BAR ? bar_line(l, text, y, draw)
                                      : text_lines(&font_text, x, y, RIGHT - x, C_TEXT, text, draw);
    return 3 + h + 3;
}

// ---------------------------------------------------------------------------
// all of them

static void measure(dm_section *s)
{
    F.s = s;
    F.marks = 0;
    for (int i = 0; i < s->nlines; i++)
        if (s->lines[i].status != ST_NONE)
            F.marks = MARK_W;
    F.height = 4;
    for (int i = 0; i < s->nlines; i++)
        F.height += s->lines[i].tall = (uint8_t)DM_MIN(fact(i, 0, false), 255);
}

static void scroll_to(int y)
{
    F.scroll = DM_CLAMP(y, 0, DM_MAX(F.height - F.h, 0));
}

static void facts_draw(void)
{
    ui_clip(0, F.y, SCR_W, F.h);
    ui_rect(SCR_BOT, 0, F.y, SCR_W, F.h, C_PANEL);
    int y = F.y + 2 - F.scroll;
    for (int i = 0; i < F.s->nlines && y < F.y + F.h; i++)
    {
        if (y + F.s->lines[i].tall > F.y)
            fact(i, y, true);
        y += F.s->lines[i].tall;
    }
    if (F.height > F.h)
    {
        const int bar = DM_MAX(F.h * F.h / F.height, 12);
        ui_round(SCR_BOT, SCR_W - 5, F.y + (F.h - bar) * F.scroll / (F.height - F.h), 3, bar, 1, C_ACC);
    }
    if (!F.s->nlines) // when memory ran out, the check has no lines but still a summary
        ui_para_center(SCR_BOT, &font_text, SCR_W / 2, F.y + F.h / 2 - 20, 200, 3, C_DIM,
                       F.s->ran ? sec_summary_shown(F.s) : "Not run yet.");
    ui_clip_off();
}

// The D-pad and the stylus move the page. True when it has moved.
static bool facts_input(void)
{
    const plat_input *in = plat_in();
    const int before = F.scroll;
    if (in->held & K_DOWN)
        F.scroll += 4;
    if (in->held & K_UP)
        F.scroll -= 4;
    if (in->repeat & K_RIGHT)
        F.scroll += F.h - 16;
    if (in->repeat & K_LEFT)
        F.scroll -= F.h - 16;
    if (in->down & K_TOUCH)
    {
        F.grabbed = in->py >= F.y && in->py < F.y + F.h;
        F.grab_y = in->py;
        F.grab_scroll = F.scroll;
        F.speed = 0;
    }
    else if (in->touching && F.grabbed)
    {
        F.scroll = F.grab_scroll + F.grab_y - in->py;
        F.speed = (F.speed + (F.scroll - before) * 16) / 2;
    }
    else if (F.speed) // let go: it rolls on a little
    {
        F.scroll += F.speed / 16;
        F.speed = F.speed * 7 / 8;
    }
    F.grabbed &= in->touching;
    scroll_to(F.scroll);
    return F.scroll != before;
}

// ---------------------------------------------------------------------------
// the top screen

// The pages of System Info, About and the changelog are only to read.
static bool has_result(const dm_section *s)
{
    return s->n_pass || s->n_warn || s->n_fail || s->skipped || s->lost;
}

static int count_draw(int x, dm_status st, int n, const char *words)
{
    char b[48];
    phrase(b, sizeof(b), words, n);
    ui_icon(SCR_TOP, ui_status_icon(st), UI_SMALL, x, 81, n ? ui_status_color(st) : C_DIMMER);
    return ui_text(SCR_TOP, &font_small, x + 15, 81, n ? C_TEXT : C_DIMMER, b) + 11;
}

// How a check went: in a word, what it counted, and its worst problem.
static void verdict_draw(const dm_section *s)
{
    const dm_status st = s->skipped ? ST_SKIP : s->status;
    const uint16_t c = st == ST_SKIP ? C_DIM : ui_status_color(st);
    ui_text(SCR_TOP, &font_big, 62, 52, c, dm_plain_word(st));
    int x = count_draw(18, ST_PASS, s->n_pass, "%d passed");
    x = count_draw(x, ST_WARN, s->n_warn, "%d {1?warning|warnings}");
    count_draw(x, ST_FAIL, s->n_fail, "%d failed");
    char worst[64];
    if (problem_words(s, worst, sizeof(worst)))
        ui_text_fit_raw(SCR_TOP, ui_width_raw(&font_bold, worst) <= SCR_W - 36 ? &font_bold : &font_small, 18, 96,
                        SCR_W - 36, c, worst);
    else
        ui_text_fit_raw(SCR_TOP, &font_text, 18, 96, SCR_W - 36, C_DIM, sec_summary_shown(s));
}

// The same result as before is a result too: say that it is a new one.
static void when_draw(const dm_section *s)
{
    char line[64] = "";
    if (F.again[0])
        phrase(line, sizeof(line), "checked again at %s", F.again);
    else if (has_result(s) && s->run_ms >= 100)
        phrase(line, sizeof(line), "took %lu.%lu s", (unsigned long)(s->run_ms / 1000),
               (unsigned long)((s->run_ms % 1000) / 100));
    ui_text_right(SCR_TOP, &font_small, SCR_W - 18, 170, C_DIMMER, line);
}

static void facts_top(const dm_section *s, const char *title)
{
    const check_info *info = catalog_find(s->id);
    const bool result = s->ran && has_result(s);
    top_page(title);
    ui_card(SCR_TOP, 8, 25, SCR_W - 16, 160);
    ui_round(SCR_TOP, 18, 33, 36, 36, 9, C_ACC);
    ui_icon(SCR_TOP, catalog_icon(s->id), UI_BIG, 24, 39, C_ON_ACC);
    if (result)
    {
        ui_text_fit(SCR_TOP, &font_bold, 62, 34, 176, C_TEXT, s->title);
        verdict_draw(s);
    }
    else
        ui_text(SCR_TOP, ui_width(&font_big, s->title) <= 176 ? &font_big : &font_bold, 62, 41, C_TEXT, s->title);
    const int y = result ? 113 : 82;
    const char *about = s->about ? s->about : info ? info->how : NULL;
    if (about)
    {
        ui_hline(SCR_TOP, 18, y, SCR_W - 36, C_LINE);
        ui_text_box(SCR_TOP, 18, y + 4, SCR_W - 36, 168 - y - 4, C_DIM, about);
    }
    else if (!result && s->summary[0] && strcmp(s->summary, "Done"))
        ui_para(SCR_TOP, &font_text, 18, y, SCR_W - 36, 4, C_DIM, sec_summary_shown(s));
    when_draw(s);
}

// ---------------------------------------------------------------------------
// the page

typedef struct
{
    dm_section *const *secs;
    int n, i;
    void (*again)(int i);
    const view_extra *extra;
    page_button buttons[3];
    int nbuttons;
} facts_page;

static void place_buttons(facts_page *p)
{
    const char *extra = p->extra ? p->extra->label() : NULL;
    p->nbuttons = 0;
    p->buttons[p->nbuttons++] = (page_button)BACK_BUTTON;
    if (extra)
        p->buttons[p->nbuttons++] = (page_button){ K_Y, extra, false };
    if (p->again)
        p->buttons[p->nbuttons++] = (page_button){ K_X, p->secs[p->i]->ran ? "Run again" : "Run", !p->secs[p->i]->ran };
    buttons_draw(p->buttons, p->nbuttons);
}

static void strip_draw(const facts_page *p)
{
    char at[16];
    ui_rect(SCR_BOT, 0, 0, SCR_W, STRIP_H, C_PANEL2);
    ui_key(SCR_BOT, 6, 4, "L", C_ACC_L, C_PANEL);
    ui_key(SCR_BOT, SCR_W - 6 - ui_key_width("R"), 4, "R", C_ACC_L, C_PANEL);
    ui_text_center(SCR_BOT, &font_bold, SCR_W / 2, ui_middle(&font_bold, 0, STRIP_H), C_TEXT, p->secs[p->i]->title);
    snprintf(at, sizeof(at), "%d/%d", p->i + 1, p->n);
    ui_text_right(SCR_BOT, &font_small, SCR_W - 26, ui_middle(&font_small, 0, STRIP_H), C_DIM, at);
}

// keep: the page stays where it was scrolled to.
static void page_draw(facts_page *p, bool keep)
{
    dm_section *s = p->secs[p->i];
    F.y = p->n > 1 ? STRIP_H : 0;
    F.h = FOOT_Y - 2 - F.y;
    F.speed = 0;
    measure(s);
    scroll_to(keep ? F.scroll : 0);
    facts_top(s, s->title);
    if (p->n > 1)
        strip_draw(p);
    facts_draw();
    place_buttons(p);
    plat_snapshot(s->id);
}

// The page that L, R or a tap on the arrows leads to.
static int other_page(const facts_page *p)
{
    if (p->n < 2)
        return p->i;
    if ((plat_in()->down & K_R) || hit(SCR_W - 60, 0, 60, STRIP_H))
        return (p->i + 1) % p->n;
    if ((plat_in()->down & K_L) || hit(0, 0, 60, STRIP_H))
        return (p->i + p->n - 1) % p->n;
    return p->i;
}

static void run_again(facts_page *p)
{
    // some checks are done at once: the button shows that one runs
    p->buttons[p->nbuttons - 1] = (page_button){ K_X, "Checking", true };
    buttons_draw(p->buttons, p->nbuttons);
    for (int i = 0; i < 15; i++)
        plat_frame();
    p->again(p->i);
    dm_rtc_sample r;
    dm_datetime d;
    if (app_rtc_time(&r) && r.ok && dm_rtc_to_datetime(&r, &d))
        snprintf(F.again, sizeof(F.again), "%02d:%02d:%02d", d.hour, d.min, d.sec);
    wait_release();
}

void view_sections_ex(dm_section *const *secs, int n, int start, void (*again)(int i), const view_extra *extra)
{
    facts_page p = { .secs = secs, .n = n, .i = DM_CLAMP(start, 0, n - 1), .again = again, .extra = extra };
    F.again[0] = 0;
    page_draw(&p, false);
    wait_release();
    for (;;)
    {
        top_refresh();
        plat_frame();
        if (plat_quit_requested())
            break;
        const uint32_t key = buttons_input(p.buttons, p.nbuttons);
        const int page = other_page(&p);
        if (key == K_B)
            break;
        if (key == K_X)
        {
            run_again(&p);
            page_draw(&p, false);
        }
        else if (key == K_Y)
        {
            wait_release();
            if (extra->press(p.i))
                page_draw(&p, true);
        }
        else if (page != p.i)
        {
            p.i = page;
            F.again[0] = 0;
            page_draw(&p, false);
        }
        else if (facts_input())
            facts_draw();
    }
    wait_release();
}

void view_sections(dm_section *const *secs, int n, int start, void (*again)(int i))
{
    view_sections_ex(secs, n, start, again, NULL);
}

void view_section(dm_section *s, void (*again)(int i))
{
    dm_section *list[1] = { s };
    view_sections_ex(list, 1, 0, again, NULL);
}
