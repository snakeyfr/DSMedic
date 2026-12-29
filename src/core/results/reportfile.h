// DS Medic - the report as a text file (DSMedic_Report.txt, reportfile.c) and
// as a web page (DSMedic_Report.html, report_page.c).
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

// They write the report, and return false on an I/O error.
bool dm_report_write(FILE *f, const dm_report_meta *m, dm_section *const *secs, int n);
bool dm_report_write_page(FILE *f, const dm_report_meta *m, dm_section *const *secs, int n);
// Renders one line the way the report does (no trailing newline).
void dm_report_line(const dm_line *l, char *out, size_t len);

#endif // DM_REPORTFILE_H
