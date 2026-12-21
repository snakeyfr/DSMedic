// DS Medic - "More Tests": clock accuracy, speaker-to-microphone test,
// stability (burn-in) test, hinge cable test, and macOS junk files on the card.
// SPDX-License-Identifier: MIT
#ifndef DM_EXTRATESTS_H
#define DM_EXTRATESTS_H

#include "dm_common.h"
#include "report.h"

// ---- clock accuracy -----------------------------------------------------------
// The RTC is timed against the CPU timer between two edges of its seconds.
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
typedef struct
{
    bool ran;
    bool mic_ok;                  // capture started
    int quiet, left, right, both; // average mic level (RMS) in each phase
} dm_audioloop;

// true when a phase's level is clearly above the quiet level.
bool dm_audioloop_heard(int quiet, int level);
void dm_audioloop_report(const dm_audioloop *a, dm_section *s);

// ---- stability (burn-in) -------------------------------------------------------------
typedef struct
{
    bool ran;
    bool cancelled;   // stopped with B
    uint32_t planned; // seconds asked for
    uint32_t seconds; // seconds it ran
    uint32_t rounds;
    uint32_t errors;
    uint32_t first_bad; // round of the first error (when errors)
    uint32_t kb;        // memory used
    int batt0, batt1;   // battery % at the start and the end, -1 unknown
    bool charging;
    bool temp_ok;           // temperature known (DS mode only)
    int32_t temp0, temp1;   // tenths of a degree Celsius at the start and the end
} dm_stability;

// The pattern word i of a round (never all zeros or all ones over a chunk).
uint32_t dm_stability_word(uint32_t round, uint32_t i);
// Checks that chunk still holds the pattern of round 'old' (skipped when old
// is DM_STAB_NONE), then fills it with the pattern of 'round', sums it two
// ways and reads it back. Returns how many words were wrong.
#define DM_STAB_NONE 0xFFFFFFFFu
uint32_t dm_stability_chunk(uint32_t *chunk, size_t words, uint32_t old, uint32_t round);
void dm_stability_report(const dm_stability *r, dm_section *s);

// ---- hinge cable ----------------------------------------------------------------------
typedef struct
{
    bool ran;
    int answer; // 0: both screens steady, 1: a screen flickered
} dm_hinge;
void dm_hinge_report(const dm_hinge *h, dm_section *s);

// ---- macOS junk files on the card --------------------------------------------------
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
