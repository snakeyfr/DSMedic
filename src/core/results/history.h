// DS Medic - Health History: how each complete check ended, kept on the card
// in DSMedic/history.csv, one line for each:
//
//   date,check,parts
//   2026-12-23 14:05,Quick,firmware=PASS power=WARN nand=PASS badblocks=0
//
// Each part goes by the id of its section in the report. badblocks comes last,
// because versions before 1.5.0 do not know it and stop reading there. Lines
// that cannot be read are left out, so a file edited on a PC does no harm.
// SPDX-License-Identifier: MIT
#ifndef DM_HISTORY_H
#define DM_HISTORY_H

#include "dm_common.h"
#include "report.h"

#define DM_HIST_PARTS 24
#define DM_HIST_HEAD "date,check,parts\r\n"

typedef struct
{
    char when[20];  // "2026-12-23 14:05", or "(clock not set)"
    char check[12]; // "Quick", "Basic" or "Full"
    int bad_blocks; // of a DSi's NAND, -1 = not counted
    uint8_t n;
    struct
    {
        char id[12];
        uint8_t status; // dm_status
    } part[DM_HIST_PARTS];
} dm_hist_entry;

// A line of the file, with its line end. Returns the length, 0 when it does not fit.
size_t dm_hist_line(const dm_hist_entry *e, char *out, size_t len);
// Reads the file: the newest max entries, oldest first. Returns how many.
int dm_hist_parse(const char *text, size_t len, dm_hist_entry *out, int max);
// How a part did, ST_NONE when that check did not have it.
dm_status dm_hist_part(const dm_hist_entry *e, const char *id);
// How all parts of a check did.
dm_counts dm_hist_counts(const dm_hist_entry *e);

#endif // DM_HISTORY_H
