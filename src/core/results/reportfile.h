// DS Medic - plain-text diagnostic report (DSMedic_Report.txt).
// SPDX-License-Identifier: MIT
#ifndef DM_REPORTFILE_H
#define DM_REPORTFILE_H

#include <stdio.h>

#include "report.h"

typedef struct
{
    const char *edition;  // which build: "TWiLight Menu++ build"
    const char *console;  // "Nintendo DSi / DSi XL"
    const char *mode;     // "DSi mode"
    const char *datetime; // "2026-12-20 14:03"
    const char *boot;     // "sd:/DSMedic.nds"
    bool privacy;
    bool cached;          // some sections reused from an earlier run
} dm_report_meta;

// Writes the report; returns false on an I/O error.
bool dm_report_write(FILE *f, const dm_report_meta *m, dm_section *const *secs, int n);
// Renders one line the way the report does (no trailing newline).
void dm_report_line(const dm_line *l, char *out, size_t len);

#endif // DM_REPORTFILE_H
