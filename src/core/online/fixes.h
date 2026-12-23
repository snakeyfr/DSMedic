// DS Medic - fixes list: advice for the problems the checks find.
//
// The list is plain text (tools/fixes.txt). A copy is built into the app,
// and Repair Mode can download a newer one from the DS Medic server
// (<server>fixes.txt). Format:
//
//   ; comment (whole lines only)
//   [fixes]
//   updated = 2026-12-21          ; shown in the app
//   [fix]
//   section  = storage            ; check id (nand, storage, ...) or *
//   status   = WARN FAIL          ; results it applies to (PASS INFO WARN FAIL, any)
//   contains = exFAT | NTFS       ; optional: text in the result line, any case,
//                                 ; | separates alternatives
//   title    = Reformat as FAT32  ; up to 36 characters
//   text     = The first part of the advice,
//   text     = and more lines join with a space. \n starts a new line.
//
// A fix with "contains" wins over one without; among equals, the first in the
// list wins. Unknown keys are ignored so newer lists still load.
// SPDX-License-Identifier: MIT
#ifndef DM_FIXES_H
#define DM_FIXES_H

#include <stddef.h>
#include <stdint.h>

#include "report.h"

#define DM_FIX_MAX 128 // the downloaded list and the built-in one together
#define DM_FIX_TITLE 37 // 36 characters
#define DM_FIX_TEXT 321 // 320 characters

typedef struct
{
    char section[12];    // check id or "*"
    uint8_t status_mask; // bit (1 << dm_status)
    char contains[128];  // alternatives separated by '|', "" = any line
    char title[DM_FIX_TITLE];
    char text[DM_FIX_TEXT];
} dm_fix;

typedef struct
{
    int n;
    char updated[16]; // from the [fixes] block of the first list loaded
    dm_fix f[DM_FIX_MAX];
} dm_fixes;

// Adds the fixes in text (len bytes, need not end in 0) to fx. Returns how
// many were added; 0 means it is not a fixes list (or an empty one).
int dm_fixes_parse(dm_fixes *fx, const char *text, size_t len);

// The best fix for a result line of a check, NULL if none.
const dm_fix *dm_fixes_find(const dm_fixes *fx, const char *section, dm_status st, const char *line);

// The list built into the app (tools/fixes.txt, see src/core/online/fixes_builtin.c).
extern const char dm_fixes_builtin[];
extern const size_t dm_fixes_builtin_len;

#endif
