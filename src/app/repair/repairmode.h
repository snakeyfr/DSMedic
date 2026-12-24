// DS Medic - Repair Mode: what its files share.
//
// Repair Mode turns the results of the checks into a list of problems. Each
// one has advice, or a repair. The EXPERIMENTAL repairs are only listed when
// they are turned on in Settings; the advice for the same problem names a
// safer way.
//
//   repairmode.c       the way through it: the offer after a check, the list, what a choice opens
//   repair_list.c      makes the list from the results of the checks
//   repair_screens.c   draws the list, the page of a problem and what came of a repair
//   repair_fat.c       file systems: the NAND's and the card's (EXPERIMENTAL)
//   repair_firmware.c  the damaged copy of the settings in the firmware (EXPERIMENTAL)
//   repair_clock.c     sets the clock
//   repair_files.c     files on the card: hidden ones from a Mac, missing or damaged ones
//   repair_io.c        the undo journal, the log, and undoing an interrupted repair
//   experimental.c     the switch for all that is EXPERIMENTAL, and what is checked before a write to the NAND
//   nand_backup.c      finds, checks and makes NAND backups
//   photo_save.c       copies the photos of the internal memory to the card
//   bootguard.c        lets DS Medic start again when the power fails during a NAND repair
//   pixelfix.c         the Stuck Pixel Fixer
//
// Every repair goes the same way:
//   1. the problem and the planned repair are explained;
//   2. what has to be there is checked, and only something missing is
//      mentioned: enough battery or the charger, and for the NAND also a
//      checked NAND backup. Firmware repairs save a copy of the flash;
//   3. the repair is planned on a fresh read of the device;
//   4. one page asks: the risk, and what will be written. For the NAND and the
//      firmware it says that DS Medic is NOT responsible for damage, and only
//      L+R+A starts the repair;
//   5. it is written by the repair engine (src/core/repair/repair.c): the original
//      data goes into an undo journal first, every sector is read back, and a
//      failed write puts everything back how it was;
//   6. the result is checked again from scratch, and undone if the check fails.
// SPDX-License-Identifier: MIT
#ifndef DM_REPAIRMODE_H
#define DM_REPAIRMODE_H

#include "app.h"

typedef enum
{
    // repairs
    FIX_NAND_FATSYNC = 0,
    FIX_NAND_PHOTO_FATSYNC,
    FIX_NAND_TWIN, // a settings file (TWLCFG) from its good twin
    FIX_CARD_FATSYNC,
    FIX_CARD_DIRTY,
    FIX_CARD_LOST,
    FIX_FW_USERCOPY,
    FIX_CLOCK,
    FIX_PIXELS,
    FIX_CARD_JUNK,  // hidden files from a Mac: moved to DSMedic/Junk
    FIX_CARD_FILES, // missing or damaged menu/loader files: new copies from the DS Medic server
    FIX_REPAIR_END, // the kinds above are repairs
    // other lines of the list
    FIX_TIP,     // advice
    FIX_DONE,    // repaired in this session
    FIX_RECHECK, // "Run the checks again"
    FIX_MORE,    // "More repair tools"
} fix_kind;

typedef struct
{
    fix_kind kind;
    dm_status st; // how bad it is; ST_INFO: nothing is wrong, DS Medic only offers to tidy up
    int sec;      // the check it came from, -1 = none
    char title[96];
    char problem[288];
    char plan[DM_FIX_TEXT + 7]; // repair: what DS Medic will do; tip: the advice; done: what it did
    char head[DM_FIX_TITLE];    // tip: the advice's title from the fixes list
    const char *path, *twin;    // FIX_NAND_TWIN: the damaged file and the good one
} fix_item;

// ---- repair_list.c -----------------------------------------------------------------
int fix_list_make(void); // makes the list from the results as they are now; returns its length
const fix_item *fix_list_at(int i);
void fix_list_count(int *repairs, int *tips, int *done); // problems with a repair, problems with advice
bool fix_is_nand(fix_kind k);
bool fix_is_card(fix_kind k);
// It changes the NAND, the firmware or a file system, and has only been
// tested on simulated consoles and cards so far.
bool fix_is_experimental(fix_kind k);
// Keeps a repair that worked for the list, as done.
void fix_list_done(const fix_item *it, const char *result);
void fix_list_pixels_done(void); // the user said that the stuck dot is gone
// FIX_CARD_FILES: the result lines of the damaged files.
int fix_list_files(const char *lines[], int max);

// ---- repair_screens.c ----------------------------------------------------------------
int fix_pick(int *sel);               // the list. Returns the chosen line, -1 = back
bool fix_detail(const fix_item *it);  // what is wrong and what DS Medic would do. true = go ahead
int fix_detail_lines(const fix_item *it, char safety[2][64], int *nsafety);
bool fix_power_ok(void);              // false: the battery is too low, and the user knows it
void fix_refused(const fix_item *it, const char *why); // "Not repaired", and nothing was changed

// ---- the repairs ----------------------------------------------------------------------
void fix_run_nand(const fix_item *it); // repair_fat.c
void fix_run_card(const fix_item *it);
void fix_run_firmware(const fix_item *it);
void fix_run_clock(const fix_item *it);
void fix_run_junk(const fix_item *it); // repair_files.c
void fix_run_files(const fix_item *it);
void fix_look_again(const fix_item *it); // runs the check that found it once more

// ---- repair_io.c ------------------------------------------------------------------------
// Undo journal DSMedic/undo.jnl (allocated in full when created). NULL when
// the card cannot hold it. Close it before plat_card_sync().
const dm_jstore *repair_journal(bool create);
void repair_journal_close(void);
// Makes the card's FAT driver write back anything pending before a repair reads the original sectors.
bool repair_journal_settle(void);
bool repair_pending(void); // a repair was interrupted, or could not be undone yet
// Identifies the device (dm_devid): never 0 when known.
uint32_t repair_fingerprint(uint32_t device);
// Saves a copy of the firmware on the card and reads it back; shown is its path, for the user.
bool firmware_backup_save(const uint8_t *fw, uint32_t size, char *shown, size_t len);

// ---- experimental.c, nand_backup.c ----------------------------------------------------------
bool nand_power_ok(void);    // 70% or the charger. Else it says so, until that is so or the user gives up
bool nand_backup_need(void); // a checked backup is on the card. Else it checks one, or offers to make one
const char *nand_backup_checked(void); // its file name, NULL = none was checked yet
bool nand_backup_make(void);
void nand_backup_tool(void);  // More repair tools: Make a NAND backup
void nand_backup_check(void); // More repair tools: Check a NAND backup

void photos_save(void);       // photo_save.c, More repair tools: Save your photos

// ---- bootguard.c: around the writing of a NAND repair --------------------------------------
const char *bootguard_words(void); // what to do when the power fails, for the page before a repair
bool bootguard_begin(void);        // false: the user would rather not go on
void bootguard_end(void);
void bootguard_tell(void);         // when something went wrong with it

#endif // DM_REPAIRMODE_H
