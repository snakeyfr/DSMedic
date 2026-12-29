// DS Medic - Repair Mode: how a problem looks, in the list and on its own page,
// and what is said when a repair does not start.
// SPDX-License-Identifier: MIT
#include "repairmode.h"
#include "lang.h"
#include "plain.h"

#include <stdio.h>
#include <string.h>

static ui_icon_id icon_of(const fix_item *it, uint16_t *c)
{
    const dm_status st = it->kind == FIX_DONE ? ST_PASS : it->st == ST_FAIL || it->st == ST_WARN ? it->st : ST_INFO;
    *c = ui_status_color(st);
    return ui_status_icon(st);
}

// What a line of the list is, in small letters below its title.
static const char *kind_words(const fix_item *it)
{
    switch (it->kind)
    {
        case FIX_TIP:
            return "Advice: what you can do";
        case FIX_DONE:
            return "Done";
        case FIX_PIXELS:
            return "You can try the Stuck Pixel Fixer";
        case FIX_CARD_JUNK:
            return "DS Medic can move them away";
        default:
            return fix_is_experimental(it->kind) ? "EXPERIMENTAL repair" : "DS Medic can fix this";
    }
}

menu_item fix_row(const fix_item *it)
{
    // a tip is short and says what helps, and the top screen says what is wrong
    menu_item r = { .label = it->kind == FIX_TIP && it->head[0] ? it->head : it->title, .note = kind_words(it), .sec = -1 };
    r.icon = icon_of(it, &r.icon_color);
    return r;
}

// ---------------------------------------------------------------------------
// the top screen: what is wrong

#define LEFT 18
#define WIDTH (SCR_W - 2 * LEFT)
#define TEXT_Y 82
#define CARD_END 185

// What makes it safe, or what to know before.
static const char *safety_note(fix_kind k)
{
    if (fix_is_nand(k))
        return "Needs a checked NAND backup. A failed repair is undone.";
    if (fix_is_card(k))
        return "Undo data is saved first. A failed repair is undone automatically.";
    if (k == FIX_FW_USERCOPY)
        return "A firmware backup is saved first. A failed write is undone.";
    if (k == FIX_CLOCK)
        return "The old clock settings are put back if the new ones fail.";
    if (k == FIX_CARD_JUNK)
        return "Nothing is deleted: they go to DSMedic/Junk with a list.";
    if (k == FIX_CARD_FILES)
        return "Each file is checked first. Old copies are kept as .bak.";
    if (k == FIX_PIXELS)
        return "Flashing colours: read the photosensitivity warning first.";
    if (k == FIX_TIP)
        return "Advice only: DS Medic changes nothing here.";
    return "";
}

// Where the safety note begins. The problem fills what is above it.
static int note_y(const fix_item *it)
{
    char lines[2][UI_LINE];
    const char *note = safety_note(it->kind);
    return CARD_END - 3 - (note[0] ? ui_wrap(&font_small, note, WIDTH, lines, 2) * font_small.step : 0);
}

static void heading(const fix_item *it, const char *page)
{
    uint16_t c;
    const ui_icon_id icon = icon_of(it, &c);
    top_page(page);
    ui_card(SCR_TOP, 8, 25, SCR_W - 16, CARD_END - 25);
    ui_disc(SCR_TOP, 34, 50, 16, ui_mix(C_PANEL, c, ui_is_light() ? 40 : 70));
    ui_icon(SCR_TOP, icon, UI_BIG, 22, 38, c);
    char lines[2][UI_LINE];
    const int n = ui_wrap_clip(&font_bold, it->title, 180, lines, 2);
    for (int i = 0; i < n; i++)
        ui_text_raw(SCR_TOP, &font_bold, 58, 50 - n * 7 + i * font_bold.step, C_TEXT, lines[i]);
}

void fix_top(const fix_item *it)
{
    heading(it, "Repair Mode");
    ui_hline(SCR_TOP, LEFT, 74, WIDTH, C_LINE);
    // the text of a repair that is done is what it did
    ui_text_box(SCR_TOP, LEFT, TEXT_Y - 3, WIDTH, CARD_END - TEXT_Y - 1, C_TEXT,
                it->kind == FIX_DONE ? it->plan : it->problem);
}

static void problem_draw(const fix_item *it)
{
    const bool done = it->kind == FIX_DONE, fine = it->st == ST_INFO;
    heading(it, it->kind == FIX_TIP ? "Advice" : done ? "Done" : "Repair");
    ui_text(SCR_TOP, &font_small, LEFT, 69, done ? C_PASS : fine ? C_INFO : C_FAIL,
            done ? "Was:" : fine ? "Found:" : "Problem found:");
    if (fix_is_experimental(it->kind))
        ui_text_right(SCR_TOP, &font_small, SCR_W - LEFT, 69, C_WARN, G_WARN " EXPERIMENTAL");
    const int y = note_y(it);
    ui_text_box(SCR_TOP, LEFT, TEXT_Y, WIDTH, y - TEXT_Y - 4, C_TEXT, it->problem);
    if (!safety_note(it->kind)[0])
        return;
    ui_hline(SCR_TOP, LEFT, y - 3, WIDTH, C_LINE);
    ui_para(SCR_TOP, &font_small, LEFT, y, WIDTH, 2, C_DIM, safety_note(it->kind));
}

// ---------------------------------------------------------------------------
// the bottom screen: what can be done about it

#define PLAN_X 14
#define PLAN_W (SCR_W - 28)
#define PLAN_Y 30
#define PLAN_H (FOOT_Y - 6 - PLAN_Y)

static bool fits(const char *text, int w, int h)
{
    static char lines[16][UI_LINE];
    return ui_wrap(&font_small, text, w, lines, DM_ARRAY_LEN(lines)) * font_small.step <= h;
}

bool fix_detail_fits(const fix_item *it)
{
    return fits(it->problem, WIDTH, note_y(it) - TEXT_Y - 4) && fits(it->plan, PLAN_W, PLAN_H);
}

// "Search online": a web search for the problem, opened on a phone from a QR
// code (the DS has no modern web browser). Only the model and the problem's
// title go into it; nothing is sent from the DS.
static void search_online(const fix_item *it)
{
    char q[160], url[240];
    snprintf(q, sizeof(q), "%s %s", A.con.name, it->title);
    if (!dm_search_url(q, url, sizeof(url)))
    {
        msg_box("Search online", "This problem could not be turned into a search.");
        return;
    }
    char explain[300];
    phrase(explain, sizeof(explain),
           "Point your phone's camera at the top screen to search the web for this problem:\n%s\n\n"
           "The search runs on your phone. Nothing is sent from the DS.",
           q);
    if (!qr_screen("Search online", url, explain, "Search: DuckDuckGo"))
        msg_box("Search online", "The search could not be turned into a QR code.");
}

static int place_buttons(const fix_item *it, page_button b[3])
{
    int n = 0;
    b[n++] = (page_button)BACK_BUTTON;
    if (it->kind < FIX_DONE) // problems can be searched for on the web
        b[n++] = (page_button){ K_Y, "Search online", false };
    if (it->kind < FIX_REPAIR_END)
        b[n++] = (page_button){ K_A, it->kind == FIX_PIXELS ? "Start" : it->kind == FIX_CARD_JUNK ? "Move them" : "Repair",
                                true };
    return n;
}

static void detail_draw(const fix_item *it, const page_button *b, int n)
{
    problem_draw(it);
    bot_page();
    ui_card(SCR_BOT, 5, 5, SCR_W - 10, FOOT_Y - 9);
    ui_text_fit(SCR_BOT, &font_bold, PLAN_X, 9, PLAN_W, C_ACC_L,
                it->kind == FIX_TIP    ? (it->head[0] ? it->head : "What you can do:")
                : it->kind == FIX_DONE ? "Result:"
                                       : "What DS Medic will do:");
    ui_hline(SCR_BOT, PLAN_X, 26, PLAN_W, C_LINE);
    ui_text_box(SCR_BOT, PLAN_X, PLAN_Y, PLAN_W, PLAN_H, C_TEXT, it->plan);
    buttons_draw(b, n);
    plat_snapshot("repair detail");
}

bool fix_detail(const fix_item *it)
{
    page_button b[3];
    const int n = place_buttons(it, b);
    detail_draw(it, b, n);
    wait_release();
    for (;;)
    {
        top_refresh();
        plat_frame();
        const uint32_t key = buttons_input(b, n);
        if (!key && !plat_quit_requested())
            continue;
        wait_release();
        if (key != K_Y)
            return key == K_A;
        search_online(it);
        detail_draw(it, b, n);
    }
}

// ---------------------------------------------------------------------------

bool fix_power_ok(void)
{
    dm_battery b;
    dm_battery_decode(plat_battery_raw(), A.hw.dsi_mode, &b);
    if (b.charging || b.bars >= 2)
        return true;
    result_box(ST_WARN, "Battery too low",
                "A repair must not be cut short by a flat battery.\n\nConnect the charger (or charge the console "
                "first), then try again. Nothing was changed.");
    return false;
}

void fix_refused(const fix_item *it, const char *why)
{
    char t[400];
    phrase(t, sizeof(t), "%s\n\nNothing was changed.", why && why[0] ? why : "The repair could not start.");
    repair_log(ST_INFO, "%s: not repaired (%s)", it->title, why && why[0] ? why : "could not start");
    result_box(ST_INFO, "Not repaired", t);
}
