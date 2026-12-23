// DS Medic - repair engine: change sets, undo journal, verified writes and
// automatic rollback.
//
// A repair is first planned as a set of whole-sector changes
// (dm_changeset). dm_tx_apply() then:
//   1. reads the current contents of every sector it will change;
//   2. stores the original and the new contents in the undo journal (a file
//      on the SD card), reads the journal back and checks it;
//   3. marks the journal WRITING, then writes the sectors one by one and
//      reads each one back to verify it;
//   4. if any write or check fails, puts every changed sector back to its
//      original contents (each verified again) and reports ROLLED_BACK.
// If the power fails half-way, the journal is left WRITING and the next
// start of DS Medic puts the originals back with dm_tx_undo().
//
//   changeset.c   the plan: sectors with their new contents
//   journal.c     the undo journal
//   repair.c      writing, checking, and taking it back
//
// The repairs themselves are planned in fix_*.c (fatfix.h).
// SPDX-License-Identifier: MIT
#ifndef DM_REPAIR_H
#define DM_REPAIR_H

#include "dm_common.h"
#include "dm_fat.h"

// ---- change sets -------------------------------------------------------------

typedef struct
{
    uint32_t sector;
    uint8_t *data; // 512 bytes: the planned contents
} dm_cs_ent;

typedef struct
{
    const dm_blockdev *bd;
    dm_cs_ent *e;
    uint32_t n, cap;
    uint32_t last; // index of the last lookup (sequential access is common)
    bool failed;   // out of memory or a read error while planning
} dm_changeset;

void dm_cs_init(dm_changeset *cs, const dm_blockdev *bd);
void dm_cs_free(dm_changeset *cs);
// Planned contents of a sector, loaded from the device on first use.
// NULL (and cs->failed) on a read error or when out of memory.
uint8_t *dm_cs_sector(dm_changeset *cs, uint32_t sector);
// Plans a whole sector.
bool dm_cs_put(dm_changeset *cs, uint32_t sector, const uint8_t data[512]);
// How many sectors will really be written: some may hold the new data already.
uint32_t dm_cs_changes(const dm_changeset *cs);
// Sets a FAT entry (value normalised like dm_fat_next: EOC = DM_FAT_EOC) in
// one FAT copy, or in every copy when copy < 0.
bool dm_cs_fat_set(dm_changeset *cs, const dm_fat *v, int copy, uint32_t cluster, uint32_t value);
// Reads a FAT entry as planned (device contents plus planned changes).
uint32_t dm_cs_fat_get(dm_changeset *cs, const dm_fat *v, int copy, uint32_t cluster);

// ---- undo journal ----------------------------------------------------------------

// Storage for the journal (a preallocated file). Offsets and lengths are
// multiples of 512. write() must only return true once the data is safely
// stored (flushed to the card).
typedef struct dm_jstore
{
    bool (*read)(void *ctx, uint32_t off, void *buf, uint32_t len);
    bool (*write)(void *ctx, uint32_t off, const void *buf, uint32_t len);
    void *ctx;
} dm_jstore;

#define DM_J_MAX_ENTRIES 1024u
#define DM_J_TABLE_SECTORS (DM_J_MAX_ENTRIES / 32u)
#define DM_J_BYTES ((1u + DM_J_TABLE_SECTORS + 2u * DM_J_MAX_ENTRIES) * 512u)

typedef enum
{
    DM_J_CLEAN = 0,   // no transaction recorded
    DM_J_ARMED = 1,   // undo data saved, nothing written yet
    DM_J_WRITING = 2, // device writes may have started: undo needed if found at start-up
    DM_J_DONE = 3,    // finished and verified
    DM_J_UNDONE = 4,  // rolled back, originals verified
    DM_J_DAMAGED = 5, // a rollback could not put everything back: undo still needed
} dm_jstate;

// The journal holds a repair that still has to be undone.
static inline bool dm_jstate_pending(uint32_t state)
{
    return state == DM_J_WRITING || state == DM_J_DAMAGED;
}

typedef enum
{
    DM_DEV_NONE = 0,
    DM_DEV_CARD = 1, // SD card / flashcart card DS Medic runs from
    DM_DEV_NAND = 2, // DSi internal NAND (decrypted view)
} dm_devid;

typedef struct
{
    bool valid; // header readable, magic and checksum correct
    uint32_t state;
    uint32_t device;
    uint32_t count;
    uint32_t dev_sectors;
    uint32_t fingerprint;
    uint32_t time;
    uint32_t seq;
    char title[64];
} dm_jinfo;

bool dm_journal_info(const dm_jstore *js, dm_jinfo *out);
// Rewrites the header with a new state and checks it was stored.
bool dm_journal_set_state(const dm_jstore *js, uint32_t state);
const char *dm_jstate_name(uint32_t state);

// ---- transactions ------------------------------------------------------------------

typedef enum
{
    DM_TX_OK = 0,      // every sector written and verified
    DM_TX_NOCHANGE,    // nothing needed changing; nothing written
    DM_TX_ABORTED,     // stopped before the device was touched
    DM_TX_ROLLED_BACK, // a write failed; every sector was put back and verified
    DM_TX_DAMAGED,     // could not put everything back; the journal is kept
} dm_tx_result;

typedef struct
{
    const dm_jstore *js;  // required: no journal, no writes
    uint32_t device;      // dm_devid, stored in the journal
    uint32_t fingerprint; // identifies the device (checked before an undo)
    uint32_t time;        // unix time, informational
    const char *title;    // what is being repaired, informational
    // Writes outside [min_sector, max_sector) are refused (safety net).
    uint32_t min_sector, max_sector;
    dm_progress_fn cb;
    void *ctx;
} dm_tx_opts;

typedef struct
{
    dm_tx_result result;
    uint32_t planned;    // sectors that differ from the plan
    uint32_t written;    // sectors written and verified
    uint32_t restored;   // sectors put back during a rollback
    uint32_t bad_sector; // sector whose write or check failed (0xFFFFFFFF = none)
    uint32_t conflicts;  // undo: sectors that match neither version
    char error[96];
} dm_tx_report;

dm_tx_result dm_tx_apply(const dm_changeset *cs, const dm_tx_opts *o, dm_tx_report *r);

// Puts back the originals recorded in the journal (after a failed check of
// a finished repair, or at start-up after an interrupted one). Refuses when
// the journal belongs to another device, or when the device no longer looks
// like an interrupted write of this journal (something else changed it).
dm_tx_result dm_tx_undo(const dm_blockdev *bd, const dm_jstore *js, uint32_t fingerprint, dm_progress_fn cb,
                        void *ctx, dm_tx_report *r);

const char *dm_tx_result_name(dm_tx_result r);

#endif // DM_REPAIR_H
