// DS Medic - fake card test: finds memory cards that hold less than they say.
//
// A fake card says that it has 64 GB, for example, but only 8 of them exist.
// In most of these cards everything that is written above that is lost. In a
// few, the card starts again from the beginning and overwrites older files.
//
// The test writes one sector to free places all over the card, reads them all
// again, and then puts back what was there before. So it changes nothing, not
// even on a card that starts again from the beginning, where a "free" place is
// really a part of some file. It finds the usual fake cards in a minute. Only
// a test that fills the whole card (H2testw or F3 on a PC) checks every byte.
// SPDX-License-Identifier: MIT
#ifndef DM_CAPACITY_H
#define DM_CAPACITY_H

#include "dm_common.h"
#include "dm_fat.h"
#include "report.h"

#define DM_CAP_PLACES 1024 // at most
#define DM_CAP_FEW 32      // with less, a card that passes was hardly tested

typedef struct
{
    bool ran;            // there is a result
    bool cancelled;      // stopped: no result, and everything was put back
    char error[64];      // why the test could not run, "" when it did
    uint32_t sectors;    // what the card says it has
    uint32_t tested;     // up to where there were places to test: the end of the card's file system
    uint32_t places;     // free places that were tested
    uint32_t lost;       // how many of them did not keep their data
    uint32_t last_good;  // the highest sector that did, 0: none
    uint32_t first_lost; // the lowest one that did not
    uint32_t repeats;    // 0, or after how many sectors the card starts again from the beginning
} dm_capacity;

// bd: the card, with a write function. salt: another number each time, so that
// what an earlier test left on a card cannot pass for this one's. False when
// there is no result (cancelled, or error says why).
bool dm_capacity_test(const dm_blockdev *bd, uint32_t salt, dm_progress_fn cb, void *ctx, dm_capacity *c);

// False when the file system ends long before the card does: nothing is known about the rest.
bool dm_capacity_whole(const dm_capacity *c);
// How many sectors the card really has, or 0 when that is not clear: then it
// is failing rather than fake.
uint32_t dm_capacity_real(const dm_capacity *c);
void dm_capacity_report(const dm_capacity *c, dm_section *s);

#endif // DM_CAPACITY_H
