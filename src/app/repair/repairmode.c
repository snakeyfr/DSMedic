// DS Medic - Repair Mode: the list of problems and the tools below it, and what
// opens when one of them is chosen (repairmode.h has the overview).
//
// The list is the third tab of the start screen. After a check, repair_mode()
// opens the same list as a page of its own.
// SPDX-License-Identifier: MIT
#include "repairmode.h"
#include "lang.h"

#include <stdio.h>
#include <string.h>

static void fix_open(const fix_item *it)
{
    if (!fix_detail(it))
        return;
    if (it->kind < FIX_REPAIR_END && !repair_resume(false))
    {
        msg_box("Repair Mode",
                "Repair Mode can be used again once the interrupted repair has been undone. Nothing was changed.");
        return;
    }
    switch (it->kind)
    {
        case FIX_PIXELS:
            if (pixel_fixer())
            {
                fix_list_done(it, "The Stuck Pixel Fixer ran, and you said that the dot is gone.");
                fix_list_pixels_done();
            }
            break;
        case FIX_FW_USERCOPY:
            fix_run_firmware(it);
            break;
        case FIX_CLOCK:
            fix_run_clock(it);
            break;
        case FIX_CARD_JUNK:
            fix_run_junk(it);
            break;
        case FIX_CARD_FILES:
            fix_run_files(it);
            break;
        default:
            if (fix_is_nand(it->kind))
                fix_run_nand(it);
            else if (fix_is_card(it->kind))
                fix_run_card(it);
            break;
    }
}

// ---------------------------------------------------------------------------
// the tools

static void run_checks(void)
{
    int ids[SEC_COUNT];
    quick_check_run(ids);
}

static void pixels(void)
{
    if (pixel_fixer())
        fix_list_pixels_done();
}

static void online(void)
{
    fixes_online();
}

static void show_log(void)
{
    if (A.repairs.nlines)
        view_section(&A.repairs, NULL);
    else
        msg_box("Repair log", "Nothing has been repaired in this session yet. Earlier repairs are listed in "
                              "DSMedic/repair_log.txt on the card.");
}

static void undo_interrupted(void)
{
    repair_resume(false);
}

// ---------------------------------------------------------------------------
// the list

#define ROWS 64

static struct
{
    menu_item item[ROWS];
    int problem[ROWS];        // its place in the list of problems, -1: none
    void (*open[ROWS])(void); // of a tool
    int n;
    char online[400];
} L;

static void add(menu_item it, int problem, void (*open)(void))
{
    if (L.n == ROWS)
        return;
    it.sec = -1;
    L.item[L.n] = it;
    L.problem[L.n] = problem;
    L.open[L.n++] = open;
}

static void add_head(const char *label)
{
    add((menu_item){ .label = label, .head = true }, -1, NULL);
}

static void add_problems(void)
{
    const int n = fix_list_make();
    bool done = false;
    for (int i = 0; i < n; i++)
    {
        const fix_item *it = fix_list_at(i);
        if (!i && it->kind != FIX_DONE)
            add_head("What the checks found");
        if (it->kind == FIX_DONE && !done)
            add_head("Repaired");
        done |= it->kind == FIX_DONE;
        add(fix_row(it), i, NULL);
    }
}

static void add_tools(void)
{
    char list[160];
    bool any = false;
    for (int i = 0; i < SEC_COUNT; i++)
        any |= A.sec[i].ran;
    fixes_describe(list, sizeof(list));
    phrase(L.online, sizeof(L.online), "Gets the newest advice for the tips from the DS Medic server. %s\n%s",
           A.set.unlock == DM_CONSENT_IN ? "It also looks for features unlocked for this console."
                                         : "Only the app's version and build are sent.",
           list);
    add_head("Tools");
    if (repair_pending())
        add((menu_item){ .label = "Undo the interrupted repair", .icon = ICO_WARNING, .icon_color = C_WARN,
                         .desc = "A repair was cut off. This puts everything back as it was before." },
            -1, undo_interrupted);
    add((menu_item){ .label = any ? "Run the checks again" : "Run the checks", .icon = ICO_REPEAT,
                     .desc = "Runs the Quick Health Check and makes this list anew. Nothing is changed." },
        -1, run_checks);
    add((menu_item){ .label = "Stuck Pixel Fixer", .icon = ICO_PIXEL,
                     .desc = "Flashes quickly changing colours over a stuck dot. Some people say that this freed one, but "
                             "there is no proof. Read its photosensitivity warning first. Nothing on the console is "
                             "changed." },
        -1, pixels);
    add((menu_item){ .label = "Check online for fixes", .icon = ICO_NETWORK, .desc = L.online }, -1, online);
    if (nand_here())
    {
        add((menu_item){ .label = "Save your photos", .icon = ICO_PHOTOS,
                         .desc = "Copies the photos from the DSi's internal memory to DSMedic/Photos on the card. It only "
                                 "reads the internal memory." },
            -1, photos_save);
        add((menu_item){ .label = "Make a NAND backup", .icon = ICO_BACKUP,
                         .desc = "Saves a copy of the NAND (about 240 MB) on the card and reads it back to check it. It "
                                 "only reads the NAND. Keep the copy on a PC, and a second one made with another tool." },
            -1, nand_backup_tool);
        add((menu_item){ .label = "Check a NAND backup", .icon = ICO_SHIELD,
                         .desc = "Compares a NAND backup on the card with the NAND: is it complete, readable and from this "
                                 "console? It only reads. Backups made with other tools can be checked too." },
            -1, nand_backup_check);
    }
    add((menu_item){ .label = "Repair log", .icon = ICO_LOG,
                     .desc = "What Repair Mode did since DS Medic was started. DSMedic/repair_log.txt on the card has "
                             "every repair." },
        -1, show_log);
}

static void list_make(void)
{
    L.n = 0;
    add_problems();
    add_tools();
}

static void list_top(int i)
{
    if (L.problem[i] >= 0)
        fix_top(fix_list_at(L.problem[i]));
    else
        top_describe("Repair Mode", L.item[i].icon, L.item[i].label, L.item[i].desc, -1);
}

static void open_row(int i)
{
    if (L.problem[i] >= 0)
    {
        const fix_item it = *fix_list_at(L.problem[i]); // the list is made anew while the repair runs
        fix_open(&it);
    }
    else
        L.open[i]();
}

page_tab fix_tab(void)
{
    static int sel;
    page_tab next;
    list_make();
    const int i = tab_pick(TAB_FIX, "Repair Mode", L.item, L.n, &sel, list_top, &next);
    if (i == LIST_NONE)
        return next;
    const uint32_t gen = A.result_gen;
    open_row(i);
    after_action(gen, "repair");
    return TAB_FIX;
}

void repair_mode(void)
{
    int sel = 0;
    for (;;)
    {
        list_make();
        const int i = menu_pick("Repair Mode", L.item, L.n, &sel, list_top);
        if (i < 0 || A.leave)
            return;
        open_row(i);
    }
}

// ---------------------------------------------------------------------------

void repair_counts(int *fixes, int *tips)
{
    int done;
    fix_list_make();
    fix_list_count(fixes, tips, &done);
}

void repair_offer(void)
{
    int fixes, tips;
    repair_counts(&fixes, &tips);
    if (!fixes)
        return;
    char t[300];
    top_console();
    phrase(t, sizeof(t),
           "The checks found %d {1?problem|problems} that Repair Mode can try to fix%s.\n\nNothing is changed until you "
           "choose a repair and confirm it.",
           fixes, tips ? ", and advice for the others" : "");
    if (ask_yes_no("Problems found", t, "Repair Mode", "See results"))
        repair_mode();
}
