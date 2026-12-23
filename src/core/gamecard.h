// DS Medic - game card test: dirty or worn contacts give wrong bits now and
// then. So the title page of a card (its header, which has a checksum) is read
// again and again, and the card is switched off and on in between, as the
// console does when a game starts. Every read has to be the same.
// SPDX-License-Identifier: MIT
#ifndef DM_GAMECARD_H
#define DM_GAMECARD_H

#include "carts.h"
#include "dm_common.h"
#include "report.h"

#define DM_GAMECARD_HEADER 512

typedef struct
{
    int reads, wrong; // how often the title page was read, and how often it came back damaged
    int silent;       // of the wrong ones: nothing came back at all
    bool known;       // at least one read was right
    dm_nds_header game;
    uint8_t good[DM_GAMECARD_HEADER];
} dm_gamecard;

// One more read of the title page. Start with a zeroed dm_gamecard.
void dm_gamecard_add(dm_gamecard *g, const uint8_t header[DM_GAMECARD_HEADER]);
// ST_PASS: every read was right, ST_WARN: some were, ST_FAIL: none, ST_NONE: not tested.
dm_status dm_gamecard_status(const dm_gamecard *g);
// The result without the name of the game, which is nobody's business in a report.
void dm_gamecard_report(const dm_gamecard *g, dm_section *s);

#endif // DM_GAMECARD_H
