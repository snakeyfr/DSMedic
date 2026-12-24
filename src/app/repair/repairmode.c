// DS Medic - Repair Mode: the way through it (repairmode.h has the overview).
// SPDX-License-Identifier: MIT
#include "repairmode.h"
#include "lang.h"

#include <stdio.h>
#include <string.h>

static void fix_open(const fix_item *it)
{
    if (!fix_detail(it))
        return;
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
// More repair tools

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

static void more_tools(void)
{
    static int sel;
    for (;;)
    {
        char about_online[400], list[160];
        fixes_describe(list, sizeof(list));
        phrase(about_online, sizeof(about_online), "Gets the newest advice for the tips from the DS Medic server. %s\n%s",
               A.set.unlock == DM_CONSENT_IN ? "It also looks for features unlocked for this console."
                                             : "Only the app's version and build are sent.",
               list);
        const menu_item items[] = {
            { "Stuck Pixel Fixer",
              "Flashes quickly changing colours over a stuck dot. Some people say that this freed one, but there is no "
              "proof. Read its photosensitivity warning first. Nothing on the console is changed.",
              -1, false, NULL },
            { "Check online for fixes", about_online, -1, false, NULL },
            { "Repair log",
              "What Repair Mode did since DS Medic was started. DSMedic/repair_log.txt on the card has every repair.",
              -1, false, NULL },
            // from here on only where the NAND can be read
            { "Save your photos",
              "Copies the photos from the DSi's internal memory to DSMedic/Photos on the card. It only reads the "
              "internal memory.",
              -1, false, NULL },
            { "Make a NAND backup",
              "Saves a copy of the NAND (about 240 MB) on the card and reads it back to check it. It only reads the "
              "NAND. Keep the copy on a PC, and a second one made with another tool.",
              -1, false, NULL },
            { "Check a NAND backup",
              "Compares a NAND backup on the card with the NAND: is it complete, readable and from this console? It only "
              "reads. Backups made with other tools can be checked too.",
              -1, false, NULL },
        };
        enum
        {
            NAND_LINES = 3
        };
        static void (*const k_open[])(void) = { pixels,           online,           show_log, photos_save,
                                                nand_backup_tool, nand_backup_check };
        int c = menu_pick("More repair tools", items, DM_ARRAY_LEN(items) - (nand_here() ? 0 : NAND_LINES), &sel, NULL);
        if (c < 0)
            return;
        k_open[c]();
    }
}

// ---------------------------------------------------------------------------

void repair_counts(int *fixes, int *tips)
{
    int done;
    fix_list_make();
    fix_list_count(fixes, tips, &done);
}

void repair_mode(void)
{
    if (!repair_resume(false))
    {
        msg_box("Repair Mode",
                "Repair Mode can be used again once the interrupted repair has been undone. Nothing was changed.");
        return;
    }
    bool any = false;
    for (int i = 0; i < SEC_COUNT; i++)
        any |= A.sec[i].ran;
    if (!any)
    {
        if (!ask_yes_no("Repair Mode",
                        "Repair Mode works from the results of the checks, and none have run yet.\n\nRun the Quick "
                        "Health Check now? It takes about a minute and changes nothing.",
                        "Run checks", "Back"))
            return;
        int ids[SEC_COUNT];
        quick_check_run(ids);
    }
    static bool intro_shown;
    if (!intro_shown)
    {
        intro_shown = true;
        msg_box("Repair Mode",
                experimental_on()
                    ? "Each problem is listed with a repair or advice. Nothing is changed until you open a repair, read "
                      "what it does and confirm it.\n\nEXPERIMENTAL repairs have only been tested on simulated consoles "
                      "and in an emulator so far."
                    : "Each problem is listed with a repair or advice. Nothing is changed until you open a repair, read "
                      "what it does and confirm it.\n\nRepairs that write straight to the NAND, a file system or the "
                      "firmware chip are experimental and turned off (Settings > Experimental tools).");
    }
    int sel = 0;
    for (;;)
    {
        int c = fix_pick(&sel);
        if (c < 0)
            return;
        fix_item it = *fix_list_at(c); // the list is made anew while the repair runs
        int ids[SEC_COUNT];
        if (it.kind == FIX_RECHECK)
            quick_check_run(ids);
        else if (it.kind == FIX_MORE)
            more_tools();
        else
            fix_open(&it);
    }
}

void repair_offer(void)
{
    int fixes, tips;
    repair_counts(&fixes, &tips);
    if (!fixes)
        return;
    char t[300];
    top_header();
    top_identity(58);
    ui_round_rect(SCR_TOP, 16, 96, SCR_W - 32, 60, C_PANEL);
    ui_text_center(SCR_TOP, &font_bold, SCR_W / 2, 106, C_ACC_L, A.quick_stopped ? "Checks stopped" : "Checks finished");
    phrase(t, sizeof(t), "%d {1?problem|problems} Repair Mode can fix", fixes);
    ui_text_center(SCR_TOP, &font_small, SCR_W / 2, 126, C_TEXT, t);
    ui_text_center(SCR_TOP, &font_small, SCR_W / 2, 138, C_DIM, "Nothing has been changed");
    phrase(t, sizeof(t),
           "The checks found %d {1?problem|problems} that Repair Mode can try to fix%s.\n\nNothing is changed until you "
           "choose a repair and confirm it.",
           fixes, tips ? ", and advice for the others" : "");
    if (ask_yes_no("Problems found", t, "Repair Mode", "See results"))
        repair_mode();
}
