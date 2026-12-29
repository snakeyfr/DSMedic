// DS Medic - the start screen. It has five tabs, each in a file of its own:
//
//   check.c   the health checks and their results
//   tests.c   every part of the console on its own
//   (Fix)     Repair Mode, in repair/repairmode.c
//   info.c    everything about this console, and reports
//   more.c    tools to install, updates, settings, feedback, about
//
// L and R go from tab to tab, B goes back to the first one.
// SPDX-License-Identifier: MIT
#include "app.h"

void after_action(uint32_t gen, const char *key)
{
    if (A.leave)
        return;
    if (A.result_gen != gen && key)
        diag_after_test(key);
    unlock_tell(); // what the server has unlocked, when it said so on the way
    update_offer(); // and whether there is a newer DS Medic
}

void menu_open(void (*open)(void), const char *key)
{
    const uint32_t gen = A.result_gen;
    open();
    after_action(gen, key);
}

bool tab_change(page_tab open, page_tab *next)
{
    const int i = tabs_input(open);
    *next = i < 0 ? open : (page_tab)i;
    if (plat_quit_requested())
        A.leave = true;
    else if (plat_in()->down & K_B)
    {
        *next = TAB_CHECK;
        if (open == TAB_CHECK)
            A.leave = ask_yes_no("Exit", "Leave DS Medic and return to the loader?", "Exit", "Stay");
    }
    else if (i < 0)
        return false;
    return true;
}

void start_screen(void)
{
    static page_tab (*const k_tabs[TAB_COUNT])(void) = { check_tab, tests_tab, fix_tab, info_tab, more_tab };
    page_tab open = TAB_CHECK;
    unlock_tell();
    update_offer();
    while (!A.leave)
        open = k_tabs[open]();
}
