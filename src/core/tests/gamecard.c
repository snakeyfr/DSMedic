// DS Medic - game card test. gamecard.h says how it works.
// SPDX-License-Identifier: MIT
#include "gamecard.h"

#include <string.h>

void dm_gamecard_add(dm_gamecard *g, const uint8_t header[DM_GAMECARD_HEADER])
{
    dm_nds_header h;
    const bool right = dm_nds_header_parse(header, DM_GAMECARD_HEADER, &h) && h.logo_crc_ok;
    g->reads++;
    if (right && !g->known)
    {
        g->known = true;
        g->game = h;
        memcpy(g->good, header, DM_GAMECARD_HEADER);
        return;
    }
    // the checksum covers most of it, the comparison all of it
    if (right && memcmp(header, g->good, DM_GAMECARD_HEADER) == 0)
        return;
    g->wrong++;
    bool same = header[0] == 0x00 || header[0] == 0xFF;
    for (int i = 1; same && i < DM_GAMECARD_HEADER; i++)
        same = header[i] == header[0];
    g->silent += same;
}

dm_status dm_gamecard_status(const dm_gamecard *g)
{
    return !g->reads ? ST_NONE : !g->known ? ST_FAIL : g->wrong ? ST_WARN : ST_PASS;
}

void dm_gamecard_report(const dm_gamecard *g, dm_section *s)
{
    switch (dm_gamecard_status(g))
    {
    case ST_PASS:
        sec_pass(s, "Game card test: all %d reads were right", g->reads);
        break;
    case ST_WARN:
        sec_warn(s, 0, "Game card test: %d of %d reads {1?was|were} wrong", g->wrong, g->reads);
        sec_note(s, "The contacts of the card or of the slot are dirty or worn.");
        break;
    case ST_FAIL:
        sec_warn(s, 0, "Game card test: the card could not be read");
        sec_note(s, "%s", g->silent == g->reads ? "Nothing came back from it."
                                                : "The contacts of the card or of the slot are dirty or worn.");
        break;
    default:
        break;
    }
}
