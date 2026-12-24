// DS Medic - "More Tests": clock accuracy, speakers to microphone, hinge cable;
// and macOS's extra files on the card.
// SPDX-License-Identifier: MIT
#ifndef DM_EXTRATESTS_H
#define DM_EXTRATESTS_H

#include "dm_common.h"
#include "report.h"

// ---- clock accuracy -----------------------------------------------------------
// The clock chip is timed against the CPU's clock, from one change of its
// seconds to another. Both run from a quartz crystal. One for clocks is within
// 20 ppm (parts per million) at 25 degrees, loses 14 ppm more at 45 degrees, and
// ages by 5 ppm a year at most (https://www.farnell.com/datasheets/2860356.pdf).
// DS Medic warns from 150 ppm on, about 13 seconds a day: its own limit, far
// outside of what the two crystals explain.
#define DM_CLOCK_OFF_PPM 150
typedef struct
{
    bool ran;
    bool stopped;        // the seconds did not change
    int64_t rtc_s;       // RTC seconds between the two edges
    uint64_t elapsed_us; // CPU timer between the same two edges
    uint32_t edge_us;    // how exactly one edge was found (poll interval)
} dm_clockacc;

// How fast the RTC runs against the CPU clock, in parts per million
// (positive: the RTC gains time). 0 when nothing was measured.
int32_t dm_clockacc_ppm(const dm_clockacc *c);
// ppm as seconds a day, in tenths (+ gains, - loses).
int32_t dm_ppm_to_day10(int32_t ppm);
void dm_clockacc_report(const dm_clockacc *c, dm_section *s);

// ---- speakers to microphone -----------------------------------------------------
// A tone counts as heard when the microphone's level is at least twice as high
// as in the quiet room before. DS Medic's own limit.
typedef struct
{
    bool ran;
    bool mic_ok;                  // capture started
    int quiet, left, right, both; // average mic level (RMS) in each phase
} dm_audioloop;

// true when a phase's level is clearly above the quiet level.
bool dm_audioloop_heard(int quiet, int level);
void dm_audioloop_report(const dm_audioloop *a, dm_section *s);

// ---- hinge cable ----------------------------------------------------------------------
// Only the user can see this one: DS Medic shows a picture and asks.
typedef struct
{
    bool ran;
    int answer; // 0: both screens steady, 1: a screen flickered
} dm_hinge;
void dm_hinge_report(const dm_hinge *h, dm_section *s);

// ---- macOS's extra files on the card -------------------------------------------------
// TWiLight Menu++ and Pico Launcher skip them (names that begin with a dot), so
// they only take up space.
typedef enum
{
    DM_JUNK_NONE = 0,
    DM_JUNK_APPLEDOUBLE, // ._name: resource fork copied by a Mac (magic 00 05 16 07)
    DM_JUNK_DSSTORE,     // .DS_Store: Finder window settings ("\0\0\0\1Bud1")
    DM_JUNK_MACDIR,      // .Trashes, .Spotlight-V100, .fseventsd, .TemporaryItems at the root
} dm_junk;

// head: the first n bytes of a file (only files whose content proves it are junk).
dm_junk dm_junk_kind(const char *name, bool is_dir, bool at_root, const uint8_t *head, size_t n);

typedef struct
{
    bool ran;
    bool truncated;    // stopped at the entry limit
    uint32_t files;    // ._ files and .DS_Store
    uint32_t dirs;     // macOS folders
    uint64_t bytes;    // their size (folders: not counted)
    uint32_t clusters; // clusters they take (at least one per file)
    uint32_t scanned;  // entries looked at
} dm_junkscan;

void dm_junk_report(const dm_junkscan *j, uint32_t cluster_bytes, dm_section *s);

#endif // DM_EXTRATESTS_H
