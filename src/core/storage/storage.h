// DS Medic - the memory card: what is on it and what is wrong with it
// (storage.c), and its speed (card_speed.c).
// SPDX-License-Identifier: MIT
#ifndef DM_STORAGE_H
#define DM_STORAGE_H

#include "dm_common.h"
#include "dm_fat.h"
#include "report.h"

typedef enum
{
    DM_TARGET_GENERIC = 0,
    DM_TARGET_TWL,  // TWiLight Menu++ / nds-bootstrap on the DSi SD slot
    DM_TARGET_PICO, // DSpico flashcart (Pico Launcher / Pico Loader)
} dm_target;

uint32_t dm_kbs(uint64_t bytes, uint64_t us); // KB per second

typedef struct
{
    const dm_blockdev *bd;
    uint32_t dev_sectors;
    dm_mbr mbr;
    bool superfloppy;
    bool gpt;
    int part_index; // the partition that counts, -1: none
    dm_fat v;
    int rc;
    dm_fsinfo fsi;
    bool fsi_ok;
    bool dirty_known, clean, no_errors;
    int backup_ok;
    int32_t fatdiff;
    dm_fat_usage usage;
    bool usage_ok;
    dm_chk_result chk;
    bool chk_ran;
} dm_storage;

typedef struct
{
    bool count_free;
    bool compare_fats;
    bool chkdsk;
    dm_progress_fn cb;
    void *ctx;
} dm_storage_opts;

bool dm_storage_analyze(dm_storage *st, const dm_blockdev *bd, const dm_storage_opts *o);
void dm_storage_report(const dm_storage *st, dm_section *s, dm_target target);
void dm_storage_describe(const dm_storage *st, dm_section *s);

// File system benchmark through stdio (works on any mounted path).
typedef struct
{
    bool ok;
    uint32_t size_kb;
    uint32_t write_kbs, read_kbs;
    uint32_t write_ms, read_ms;
    uint32_t rand_iops; // reads of 4 KB per second, all over the file
    bool verify_ok;
    uint32_t mismatch_at;
    uint32_t longest_read_us; // the longest wait for one of the small reads
    bool cancelled;
    char error[64];
} dm_bench;

bool dm_bench_run(const char *path, uint32_t size_kb, dm_progress_fn cb, void *ctx, dm_bench *b);
void dm_bench_report(const dm_bench *b, dm_section *s);

// Deterministic test pattern (xorshift32)
void dm_pattern_fill(uint8_t *buf, uint32_t len, uint32_t *state);

#endif // DM_STORAGE_H
