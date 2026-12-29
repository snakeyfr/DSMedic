// DS Medic - All Tests > Slots > Game Card Test (beta): reads the title page
// of the card in the game card slot again and again to find dirty contacts.
// It only reads, and it never touches the saved game.
//
// Only a DSi that runs DS Medic from its SD card can do this: on a DS, the
// flashcart with DS Medic is in that slot.
// SPDX-License-Identifier: MIT
#include "app.h"
#include "lang.h"

#include <string.h>

#define STARTS 12 // how often the card is switched off and on
#define READS 8   // of its title page, each time

static const char k_title[] = "Game Card Test";

static void tell(const dm_gamecard *g)
{
    static const char k_clean[] =
        "Take the card out and clean its gold contacts with a cotton swab and a little isopropyl alcohol. Let it dry "
        "and test it again.\n\nIf other cards fail, too, it is the slot.";
    char t[400], game[48] = "";
    if (g->known)
        phrase(game, sizeof(game), "%-s (%-s)", g->game.title[0] ? g->game.title : "?", g->game.gamecode);
    const dm_status st = dm_gamecard_status(g);
    if (st == ST_PASS)
        phrase(t, sizeof(t), "%-s\n\nIts title page was read %d times, and every read was right. The contacts are fine.",
               game, g->reads);
    else if (st == ST_WARN)
        phrase(t, sizeof(t), "%-s\n\n%d of %d reads {2?was|were} wrong. %s", game, g->wrong, g->reads, k_clean);
    else
        phrase(t, sizeof(t), "%s\n\n%s",
               g->silent == g->reads ? "Nothing came back from the card." : "Every read came back damaged.", k_clean);
    result_box(st, st == ST_PASS ? "The card reads fine" : st == ST_WARN ? "Dirty contacts" : "The card cannot be read", t);
}

static bool read_card(dm_gamecard *g)
{
    uint8_t header[DM_GAMECARD_HEADER];
    bool go = true;
    memset(g, 0, sizeof(*g));
    plat_sleep_allowed(false);
    work_begin(k_title, "Reading the card again and again...");
    for (int i = 0; i < STARTS && go; i++)
    {
        plat_slot1_restart();
        for (int k = 0; k < READS; k++)
        {
            plat_slot1_header(header);
            dm_gamecard_add(g, header);
        }
        go = work_tick((i + 1) * 100 / STARTS, NULL);
    }
    plat_slot1_end();
    work_end();
    plat_sleep_allowed(true);
    return go;
}

void game_card_test(void)
{
    if (!plat_slot1_can(&A.hw))
    {
        msg_box(k_title, app_on_dsi_sd() ? "The program that started DS Medic does not let it use the game card slot.\n\nStart "
                                           "DS Medic another way, for example from Unlaunch."
                                         : "Only a DSi that runs DS Medic from its SD card can do this: elsewhere the game "
                                           "card slot is in use, or cannot be switched.");
        return;
    }
    while (!A.leave && ask_yes_no(k_title,
                                  "Put a DS or DSi game card into the slot.\n\nDS Medic reads its title page again and "
                                  "again to find dirty contacts. It only reads, and never touches the saved game.",
                                  "Start", "Done"))
    {
        bool in = false;
        if (!plat_slot1_status(NULL, &in) || !in)
        {
            msg_box(k_title, "There is no game card in the slot.");
            continue;
        }
        dm_gamecard g;
        if (!read_card(&g))
            continue;
        A.gamecard = g;
        run_slots(false);
        tell(&g);
    }
}
