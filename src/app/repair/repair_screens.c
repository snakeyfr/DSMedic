// DS Medic - Repair Mode: its screens.
//
// The list of problems, the page of one of them, and what came of a repair.
// SPDX-License-Identifier: MIT
#include "repairmode.h"
#include "lang.h"
#include "plain.h"

#include <stdio.h>
#include <string.h>

// A preview: text that does not fit ends in "...".
static void draw_preview(int scr, int x, int y, int cols, int max_lines, uint16_t col, const char *text)
{
    char lines[12][64];
    int n = ui_wrap_clip(text, cols, lines, max_lines < 12 ? max_lines : 12);
    for (int i = 0; i < n; i++)
        ui_text(scr, &font_small, x, y + i * 11, col, lines[i]);
}

// The mark in front of a line: what it is, or how bad.
static void mark(const fix_item *it, const char **g, uint16_t *c)
{
    if (it->kind == FIX_DONE)
    {
        *g = G_CHECK;
        *c = C_PASS;
    }
    else if (it->kind > FIX_DONE)
    {
        *g = G_RIGHT;
        *c = C_ACC_L;
    }
    else if (it->st == ST_FAIL)
    {
        *g = G_CROSS;
        *c = C_FAIL;
    }
    else if (it->st == ST_WARN)
    {
        *g = G_WARN;
        *c = C_WARN;
    }
    else
    {
        *g = G_INFO;
        *c = C_INFO;
    }
}

// ---------------------------------------------------------------------------
// the list

// What a line is, in small letters below its title.
static const char *kind_words(const fix_item *it, uint16_t *c)
{
    switch (it->kind)
    {
    case FIX_TIP:
        *c = C_INFO;
        return "Advice: what you can do";
    case FIX_DONE:
        *c = C_PASS;
        return "Done";
    case FIX_RECHECK:
        *c = C_DIM;
        return "To see what is left";
    case FIX_MORE:
        *c = C_DIM;
        return nand_here() ? "Pixel fixer, backup, online, log" : "Pixel fixer, online, log";
    case FIX_PIXELS:
        *c = C_INFO;
        return "You can try the Stuck Pixel Fixer";
    case FIX_CARD_JUNK:
        *c = C_INFO;
        return "DS Medic can move them away";
    default:
        *c = fix_is_experimental(it->kind) ? C_WARN : C_ACC_L;
        return fix_is_experimental(it->kind) ? "EXPERIMENTAL repair" : "DS Medic can fix this";
    }
}

static void list_top(const fix_item *it)
{
    int nfix, ntip, ndone;
    fix_list_count(&nfix, &ntip, &ndone);
    top_header();
    char b[64];
    if (nfix || ntip)
        phrase(b, sizeof(b), "%d {1?repair|repairs} " G_BULLET " %d {2?tip|tips}", nfix, ntip);
    else if (ndone)
        phrase(b, sizeof(b), "Nothing left to repair");
    else
        phrase(b, sizeof(b), "No problems found by the checks that ran");
    ui_text_center(SCR_TOP, &font_small, SCR_W / 2, 58, nfix ? C_ACC_L : C_DIM, b);
    ui_round_rect(SCR_TOP, 6, 72, SCR_W - 12, 116, C_PANEL);
    const char *g;
    uint16_t gc;
    mark(it, &g, &gc);
    ui_text(SCR_TOP, &font_small, 12, 78, gc, g);
    ui_text_fit(SCR_TOP, &font_bold, 22, 76, C_ACC_L, it->title, 36);
    const char *text = it->problem, *hint = "A: what you can do";
    if (it->kind == FIX_RECHECK)
    {
        text = "Runs the Quick Health Check once more and makes this list anew. Nothing is changed.";
        hint = "A: start";
    }
    else if (it->kind == FIX_MORE)
    {
        text = nand_here() ? "The Stuck Pixel Fixer, a backup of the NAND, the newest advice from the internet, and a log of "
                             "what Repair Mode did."
                           : "The Stuck Pixel Fixer, the newest advice from the internet, and a log of what Repair Mode did.";
        hint = "A: open";
    }
    else if (it->kind == FIX_DONE)
    {
        text = it->plan; // what the repair did
        hint = "A: details";
    }
    else if (it->kind < FIX_REPAIR_END)
        hint = "A: see the repair";
    draw_preview(SCR_TOP, 12, 93, 38, 7, C_TEXT, text);
    ui_text_right(SCR_TOP, &font_small, SCR_W - 12, 175, C_ACC_L, hint);
}

#define ROWS 6
#define ROW_H 25
#define ROW_Y0 21

static void list_draw(int n, int sel, int first)
{
    ui_clear(SCR_BOT, C_BG);
    char right[16];
    snprintf(right, sizeof(right), "%d/%d", sel + 1, n);
    bot_title("Repair Mode", right);
    for (int r = 0; r < ROWS && first + r < n; r++)
    {
        const fix_item *it = fix_list_at(first + r);
        int y = ROW_Y0 + r * ROW_H;
        bool on = first + r == sel;
        ui_round_rect(SCR_BOT, 2, y, SCR_W - 10, ROW_H - 1, on ? C_SEL : C_PANEL);
        const char *g;
        uint16_t gc, wc;
        mark(it, &g, &gc);
        ui_text(SCR_BOT, &font_small, 7, y + 7, gc, g);
        ui_text_fit(SCR_BOT, &font_bold, 18, y, on ? C_WHITE : C_TEXT, it->title, 37);
        const char *words = kind_words(it, &wc);
        ui_text(SCR_BOT, &font_small, 18, y + 13, wc, words);
    }
    if (n > ROWS)
    {
        int track = ROWS * ROW_H;
        int h = DM_MAX(track * ROWS / n, 8);
        int y = ROW_Y0 + (track - h) * first / (n - ROWS);
        ui_rect(SCR_BOT, SCR_W - 5, ROW_Y0, 3, track, C_PANEL2);
        ui_rect(SCR_BOT, SCR_W - 5, y, 3, h, C_ACC_D);
    }
    bot_footer("A/tap: open  B: back  " G_UP G_DOWN ": move");
}

int fix_pick(int *sel)
{
    int n = fix_list_make();
    int cur = DM_CLAMP(*sel, 0, n - 1), first = 0, choose = -1;
    bool redraw = true;
    wait_release();
    while (choose < 0)
    {
        first = DM_CLAMP(first, cur - ROWS + 1, cur); // keeps the chosen line on screen
        if (redraw)
        {
            list_draw(n, cur, first);
            list_top(fix_list_at(cur));
            plat_snapshot("repair list");
        }
        top_refresh();
        plat_frame();
        const plat_input *in = plat_in();
        int old = cur;
        if (in->repeat & K_DOWN)
            cur = (cur + 1) % n;
        if (in->repeat & K_UP)
            cur = (cur + n - 1) % n;
        if (in->repeat & K_RIGHT)
            cur = DM_MIN(cur + ROWS, n - 1);
        if (in->repeat & K_LEFT)
            cur = DM_MAX(cur - ROWS, 0);
        if (hit(0, ROW_Y0, SCR_W - 8, ROWS * ROW_H))
        {
            int i = first + (in->py - ROW_Y0) / ROW_H;
            if (i < n)
            {
                if (i == cur)
                    choose = i;
                cur = i;
            }
        }
        if (in->down & K_A)
            choose = cur;
        redraw = cur != old;
        if (in->down & K_B)
            break;
    }
    *sel = cur;
    wait_release();
    return choose;
}

// ---------------------------------------------------------------------------
// the page of one problem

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

// Lines left for the text on the detail screen's top panel; the safety note (sl, *ns lines) takes its bottom.
int fix_detail_lines(const fix_item *it, char sl[2][64], int *ns)
{
    const char *safety = safety_note(it->kind);
    *ns = safety[0] ? ui_wrap(safety, 38, sl, 2) : 0;
    int ys = 186 - *ns * 11;
    return (ys - 4 - 90) / 11;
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
           "Point your phone's camera at the top screen to search the web for this problem:\n\n  %s\n\nThe "
           "search runs on your phone. Nothing is sent from the DS, and no serial numbers or addresses are in it.",
           q);
    if (!qr_screen("Search online", url, explain, "Search: DuckDuckGo"))
        msg_box("Search online", "The search could not be turned into a QR code.");
}

static void draw_detail(const fix_item *it, bool action, bool search)
{
    top_header();
    ui_round_rect(SCR_TOP, 6, 58, SCR_W - 12, 130, C_PANEL);
    const char *g;
    uint16_t gc;
    mark(it, &g, &gc);
    ui_text(SCR_TOP, &font_small, 12, 63, gc, g);
    ui_text_fit(SCR_TOP, &font_bold, 22, 61, C_ACC_L, it->title, 36);
    // the safety note sits at the bottom of the panel, the problem fills the rest
    char sl[2][64];
    int ns, nl = fix_detail_lines(it, sl, &ns);
    int ys = 186 - ns * 11;
    const bool done = it->kind == FIX_DONE, fine = it->st == ST_INFO;
    ui_text(SCR_TOP, &font_small, 12, 78, done ? C_PASS : (fine ? C_INFO : C_FAIL),
            done ? "Was:" : (fine ? "Found:" : "Problem found:"));
    if (fix_is_experimental(it->kind))
        ui_text_right(SCR_TOP, &font_small, SCR_W - 12, 78, C_WARN, G_WARN " EXPERIMENTAL");
    draw_wrapped(SCR_TOP, 12, 90, 38, nl, C_TEXT, it->problem);
    if (ns)
    {
        ui_hline(SCR_TOP, 12, ys - 3, SCR_W - 24, C_LINE);
        for (int i = 0; i < ns; i++)
            ui_text(SCR_TOP, &font_small, 12, ys + i * 11, C_DIM, sl[i]);
    }

    ui_clear(SCR_BOT, C_BG);
    bot_title(it->kind == FIX_TIP ? "Advice" : (it->kind == FIX_DONE ? "Done" : "Repair"), "");
    const char *head = it->kind == FIX_TIP    ? (it->head[0] ? it->head : "What you can do:")
                       : it->kind == FIX_DONE ? "Result:"
                                             : "What DS Medic will do:";
    ui_text(SCR_BOT, &font_bold, 8, 22, C_ACC_L, head);
    draw_wrapped(SCR_BOT, 8, 38, 40, 9, C_TEXT, it->plan);
    const char *go = it->kind == FIX_PIXELS ? "A: Start" : (it->kind == FIX_CARD_JUNK ? "A: Move them" : "A: Repair");
    if (action && search)
    {
        bot_button(6, 146, 78, 28, go, true);
        bot_button(89, 146, 78, 28, "Y: Search", false);
        bot_button(172, 146, 78, 28, "B: Back", false);
        bot_footer("A: go ahead  Y: search online  B: back");
    }
    else if (action)
    {
        bot_button(14, 146, 108, 28, go, true);
        bot_button(134, 146, 108, 28, "B: Back", false);
        bot_footer("A: go ahead  B: back");
    }
    else if (search)
    {
        bot_button(14, 146, 108, 28, "Y: Search online", false);
        bot_button(134, 146, 108, 28, "B: Back", true);
        bot_footer("Y: search online  A/B: back");
    }
    else
    {
        bot_button(88, 146, 80, 28, "B: Back", true);
        bot_footer("A/B: back");
    }
    plat_snapshot("repair detail");
}

bool fix_detail(const fix_item *it)
{
    bool action = it->kind < FIX_REPAIR_END;
    // problems (repairs and tips) can be searched for on the web
    bool search = it->kind < FIX_DONE;
    draw_detail(it, action, search);
    wait_release();
    for (;;)
    {
        top_refresh();
        plat_frame();
        const plat_input *in = plat_in();
        bool go = action && ((in->down & K_A) || (search ? hit(6, 146, 78, 28) : hit(14, 146, 108, 28)));
        if (go)
        {
            wait_release();
            return true;
        }
        if (search && ((in->down & K_Y) || (action ? hit(89, 146, 78, 28) : hit(14, 146, 108, 28))))
        {
            wait_release();
            search_online(it);
            draw_detail(it, action, search);
            continue;
        }
        bool back = (in->down & K_B) || (!action && (in->down & K_A)) || plat_quit_requested() ||
                    (action ? hit(search ? 172 : 134, 146, search ? 78 : 108, 28)
                            : (search ? hit(134, 146, 108, 28) : hit(88, 146, 80, 28)));
        if (back)
        {
            wait_release();
            return false;
        }
    }
}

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
