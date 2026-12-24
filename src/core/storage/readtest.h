// DS Medic - Read Test: reads the memory card and counts the sectors that it
// does not give back. It never writes.
//
// A memory card corrects small errors in its flash memory by itself. When
// there are too many, it answers with an error in place of the data: bit 21 of
// the card status, CARD_ECC_FAILED (SD Physical Layer Simplified
// Specification, "Card Status"; also in Linux, include/linux/mmc/mmc.h).
// badblocks(8) on Linux finds bad places the same way when it only reads.
//
// What it cannot find is data that came back wrong without an error. For that,
// File Check shows a file's checksum, to compare it with the download's.
// SPDX-License-Identifier: MIT
#ifndef DM_READTEST_H
#define DM_READTEST_H

#include "dm_common.h"
#include "dm_fat.h"
#include "report.h"

#define DM_READTEST_BLOCK 64    // sectors at a time: 32 KB
#define DM_READTEST_GIVE_UP 200 // bad sectors: then it is clear that the card is failing

typedef struct
{
    bool ran;            // there is a result
    bool whole;          // the whole card, not only what is in use
    bool to_fs_end;      // the card did not say how big it is: up to the end of its file system
    bool stopped;        // by the user: what was read until then counts
    bool gave_up;        // after too many bad sectors
    char error[64];      // why the test could not run, "" when it did
    uint32_t total;      // sectors to read
    uint32_t done;       // tried so far
    uint32_t bad;        // could not be read, not even alone
    uint32_t bad_used;   // of them: part of a file, a folder or the file table
    uint32_t second_try; // blocks that could only be read the second time
    uint32_t longest_ms; // that one block took
    uint64_t us;         // that reading took
} dm_readtest;

// whole: every sector of the card; otherwise the part of its file system that
// is in use. False when there is no result (error says why).
bool dm_readtest_run(const dm_blockdev *bd, bool whole, dm_progress_fn cb, void *ctx, dm_readtest *r);

// How fast it was, in KB/s.
uint32_t dm_readtest_speed(const dm_readtest *r);
dm_status dm_readtest_status(const dm_readtest *r);
void dm_readtest_report(const dm_readtest *r, dm_section *s);

#endif // DM_READTEST_H
