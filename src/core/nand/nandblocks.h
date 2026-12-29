// DS Medic - reads the DSi's NAND block by block and counts the bad ones.
//
// The flash memory of a DSi is in one chip with a controller of its own. The
// controller corrects small errors, and when a block wears out, it uses a
// spare one in its place. That happens inside the chip, without a word to the
// console: 240 MB of its 256 hold data, the rest is there for this (GBATEK,
// "DSi SD/MMC Internal NAND Layout"; https://dsibrew.org/wiki/NAND). So the
// few bad blocks that flash memory has from the factory on, up to 40 of 2048
// in a chip of this size (Samsung K9F2G08U0C data sheet, "Valid Block"),
// cannot be counted from outside.
//
// What can be found is a block that the controller does not get back any
// more. It stops sending data then, and its next answer has a bit set for
// "internal ECC was applied but failed to correct the data" (JESD84-A43, the
// MMC standard: "Block read" and "Card status"). Linux finds bad places the
// same way (drivers/mmc/core/block.c). A healthy NAND has none.
//
// What the number means is a choice of this project, because no public source
// has numbers for a DSi: one or two are called normal, more are a warning, and
// the health is 100% less 1% for each. The result says so next to it. A file on
// a bad block is a finding of its own, however few there are.
//
// Nothing is written.
// SPDX-License-Identifier: MIT
#ifndef DM_NANDBLOCKS_H
#define DM_NANDBLOCKS_H

#include "dm_common.h"
#include "dsinand.h"
#include "report.h"

// 128 KB: a block of the DSi's own menus, and also what flash memory of this
// size erases at once.
#define DM_BLOCK_SECTORS 256u
#define DM_BLOCKS_MAX (DM_DSI_NAND_245 / DM_BLOCK_SECTORS)
#define DM_BLOCKS_GIVE_UP 50 // bad blocks: then it is clear that the chip is failing
#define DM_BLOCKS_FEW 2      // so many are called normal

typedef enum
{
    DM_BLOCK_UNREAD,
    DM_BLOCK_GOOD,
    DM_BLOCK_SECOND_TRY, // all of it came back, but only when it was read again
    DM_BLOCK_BAD,
} dm_block_state;

// What a bad block takes with it. The worst comes last.
typedef enum
{
    DM_LOST_NOTHING,
    DM_LOST_UNKNOWN, // its partition could not be opened, so nobody knows
    DM_LOST_FILE,    // a part of a file or a folder
    DM_LOST_TABLE,   // of a partition: its first sector, its file table or its top folder
    DM_LOST_START,   // the partition table, or the program that starts the DSi
} dm_block_loss;

#define DM_LOST_NAME 80

typedef struct
{
    uint32_t block;
    uint32_t sector;         // the first one that could not be read (16 KB at a time)
    uint32_t status;         // the chip's answer to it, see DM_CHIP_ERRORS. 0 = none
    dm_block_loss loss;
    bool photos;             // ... in the partition with the photos
    uint32_t files;          // how many files and folders have a part there
    char file[DM_LOST_NAME]; // one of them
} dm_bad_block;

typedef struct
{
    uint32_t total;      // blocks of the NAND
    uint32_t done;       // read so far
    uint32_t bad;
    uint32_t second_try;
    bool stopped;        // by the user: what was read until then counts
    bool gave_up;        // after DM_BLOCKS_GIVE_UP bad ones, or when not even the first ones could be read
    bool in_parts;       // whole blocks did not work on this console: read 16 KB at a time
    bool no_memory;      // nothing was read
    uint32_t timed;      // blocks that came at the first try ...
    uint64_t us;         // ... and how long they took together
    uint32_t slowest;    // the one of them that took the longest ...
    uint32_t slowest_us; // ... and how long
    uint8_t state[DM_BLOCKS_MAX]; // dm_block_state of each
    dm_bad_block list[DM_BLOCKS_GIVE_UP]; // the bad ones
} dm_blocks;

// The errors that a chip can report about its own memory: ECC failed, its
// controller failed, any other error (JESD84-A43, "Card status", bits 21 to
// 19). Bit 31, "out of range", also comes after a good read that ends at the
// last sector, so it is left out, as in Linux.
#define DM_CHIP_ECC_FAILED (1u << 21)
#define DM_CHIP_ERRORS (7u << 19)

// Reads sectors as they are on the chip, all with one command, into memory at
// a multiple of 32. True when the data came. status: what the chip answered at
// the end, 0 when that is not known.
typedef bool (*dm_chip_read_fn)(uint32_t sector, uint32_t count, void *buf, uint32_t *status);

// Reads every block, and works out what is on the bad ones. n: the result of
// the NAND check, for its partitions. cb is called after each block. False
// when nothing was read.
bool dm_blocks_read(dm_blocks *b, dm_nand *n, dm_chip_read_fn read, dm_progress_fn cb, void *ctx);

// The worst that happened to what is stored there.
dm_block_loss dm_blocks_loss(const dm_blocks *b);
// What to make of the number of bad blocks alone, without what is stored there.
dm_status dm_blocks_status(const dm_blocks *b);
int dm_blocks_health(const dm_blocks *b); // in %, -1 when not every block was read
void dm_blocks_report(const dm_blocks *b, dm_section *s); // b: NULL when there was no memory for it

#endif // DM_NANDBLOCKS_H
