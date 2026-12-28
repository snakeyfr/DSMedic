// DS Medic - is a NAND backup complete, readable and from this console?
//
// Every DSi's NAND is encrypted with keys of its own. That gives two things:
//   - only a backup of this console can be decrypted with this console's keys;
//   - the console never has to hand these keys out: the NAND read twice, as it
//     is on the chip and decrypted, gives the key stream, and the same key
//     stream decrypts the backup.
//
// The check reads the whole file once and compares it with the NAND. A backup
// that is not an exact copy any more, because the console was used since, is
// decrypted and looked through like the NAND itself: partition table, FAT,
// system files and the SHA-1 of every installed title.
// Nothing is written.
// SPDX-License-Identifier: MIT
#ifndef DM_NANDBACKUP_H
#define DM_NANDBACKUP_H

#include "carts.h"
#include "dm_common.h"

typedef enum
{
    DM_NB_EXACT,      // good: exactly what the NAND holds now
    DM_NB_OLDER,      // good: from this console and sound in itself; the NAND has changed since
    DM_NB_CUT,        // it ends too early
    DM_NB_FOREIGN,    // not from this console, or not a NAND backup at all
    DM_NB_UNREADABLE, // the card fails while the file is read
    DM_NB_DAMAGED,    // complete, but something in it is damaged: result.why
    DM_NB_NAND_ERROR, // the NAND itself cannot be read
    DM_NB_STOPPED,    // stopped by the user, or not enough memory
} dm_nb_verdict;

typedef struct
{
    const dm_blockdev *file;  // the backup; num_sectors: how many whole sectors it has
    const dm_blockdev *raw;   // the NAND as it is on the chip
    const dm_blockdev *plain; // the NAND decrypted
    const uint8_t *tail;      // what follows the last whole sector (the 64-byte footer), or NULL
    uint32_t tail_len;
    const uint8_t *sha1;      // the SHA-1 that was saved with the backup, or NULL
    dm_progress_fn cb;
    void *ctx;
} dm_nb_in;

typedef struct
{
    dm_nb_verdict verdict;
    uint32_t sectors;     // what a complete backup has
    uint32_t bad_sector;  // DM_NB_UNREADABLE, DM_NB_NAND_ERROR: where
    uint32_t changed_pct; // DM_NB_OLDER: how much of the NAND has changed since, at least 1
    int titles;           // DM_NB_OLDER: installed titles whose SHA-1 was right
    bool sha1_ok;         // the saved SHA-1 matches
    char why[160];        // DM_NB_DAMAGED: what. DM_NB_OLDER: what was wrong on the NAND already then, or ""
} dm_nb_result;

dm_nb_verdict dm_nand_backup_check(const dm_nb_in *in, dm_nb_result *r);

static inline bool dm_nand_backup_good(dm_nb_verdict v)
{
    return v == DM_NB_EXACT || v == DM_NB_OLDER;
}

// The SHA-1 in a .sha1 file: 40 hex digits, then anything.
bool dm_sha1_text(const char *text, uint8_t out[20]);

// Files on the card that can be NAND backups: about as big as a NAND, or
// called like one. Looks where the usual tools put them: the root folder,
// DSMedic, and nand.bin in a folder of its own (Safe NAND Manager, dumpTool).
// DS Medic's own nand_incomplete.bin is left out: parts of it are missing.
typedef struct
{
    char path[96]; // from the card's root: "/DSMedic/nand_backup.bin"
    uint32_t size;
} dm_nb_file;

#define DM_NB_FILE_MIN 0xF000000u              // 240 MB, the size of nearly every DSi's NAND
#define DM_NB_FILE_MAX (0xF580000u + 0x10000u) // 245.5 MB, the other size, with room for a footer
int dm_nand_backup_files(const dm_vfs *fs, dm_nb_file *out, int max);

#endif // DM_NANDBACKUP_H
