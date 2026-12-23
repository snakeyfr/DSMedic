// DS Medic - Health History: the scores of each complete check, kept on the
// card in DSMedic/history.csv, one line for each:
//
//   date,check,score,parts
//   2026-12-23 14:05,Quick,87,firmware=100 power=74 clock=100
//
// Each part goes by the id of its section in the report. Lines that cannot be
// read are left out, so a file edited on a PC does no harm.
// SPDX-License-Identifier: MIT
#ifndef DM_HISTORY_H
#define DM_HISTORY_H

#include "dm_common.h"

#define DM_HIST_PARTS 20
#define DM_HIST_HEAD "date,check,score,parts\r\n"

typedef struct
{
    char when[20];  // "2026-12-23 14:05", or "(clock not set)"
    char check[12]; // "Quick", "Basic" or "Full"
    uint8_t score;  // 0-100
    uint8_t n;
    struct
    {
        char id[12];
        uint8_t score;
    } part[DM_HIST_PARTS];
} dm_hist_entry;

// A line of the file, with its line end. Returns the length, 0 when it does not fit.
size_t dm_hist_line(const dm_hist_entry *e, char *out, size_t len);
// Reads the file: the newest max entries, oldest first. Returns how many.
int dm_hist_parse(const char *text, size_t len, dm_hist_entry *out, int max);
// The score of a part, -1 when that check did not have it.
int dm_hist_part(const dm_hist_entry *e, const char *id);

#endif // DM_HISTORY_H
