// DS Medic - the last tab: what is not about this console's health.
// SPDX-License-Identifier: MIT
#include "app.h"
#include "lang.h"

#include <string.h>

static void leave(void)
{
    A.leave = ask_yes_no("Exit", "Leave DS Medic and return to the loader?", "Exit", "Stay");
}

page_tab more_tab(void)
{
    enum { UPDATES = 1 };
    static const menu_item k_items[] = {
        { .label = "Install Tools", .note = "homebrew apps", .icon = ICO_TOOLBOX, .sec = -1,
          .desc = "Tools and replacement files from the DS Medic server. Each file is checked before it goes on the card. "
                  "Tools that change the NAND are marked as experimental." },
        { .label = "Updates", .note = "newer version?", .icon = ICO_UPDATE, .sec = -1,
          .desc = "Finished versions of DS Medic, or the next one before it is finished. Nothing is installed until you "
                  "say so." },
        { .label = "Settings", .note = "language, look, privacy", .icon = ICO_GEAR, .sec = -1,
          .desc = "Language, colours, privacy, how the checks work, and a switch for everything that goes online." },
        { .label = "Feedback", .name = "Send Feedback", .note = "tell us", .icon = ICO_SPEECH, .sec = -1,
          .desc = "Tell us about a problem, an idea or what you like. DS Medic keeps getting better with it. You type it "
                  "on the touch screen and read it before it goes." },
        { .label = "About", .note = "news, AI notice", .icon = ICO_ABOUT, .sec = -1,
          .desc = "What is new, how DS Medic is made and how AI helps, and its pages for your phone." },
        { .label = "Exit", .note = "leave DS Medic", .icon = ICO_EXIT, .sec = -1,
          .desc = "Back to the loader. B on the first tab does the same." },
    };
    static const struct
    {
        void (*open)(void);
        const char *key; // names it when the user is asked "Upload info?"
    } k_open[DM_ARRAY_LEN(k_items)] = {
        { tools_menu, "tools" }, { update_menu, NULL }, { settings_menu, NULL },
        { feedback_menu, NULL }, { about_menu, NULL },  { leave, NULL },
    };
    static int sel;
    page_tab next;
    menu_item items[DM_ARRAY_LEN(k_items)];
    char out[40];
    memcpy(items, k_items, sizeof(items));
    if (update_found())
    {
        phrase(out, sizeof(out), "%s is out", update_found());
        items[UPDATES].note = out;
    }
    const int i = tab_pick(TAB_MORE, "More", items, DM_ARRAY_LEN(items), &sel, NULL, &next);
    if (i == LIST_NONE)
        return next;
    menu_open(k_open[i].open, k_open[i].key);
    return TAB_MORE;
}
