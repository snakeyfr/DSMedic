// DS Medic - FAT repairs for the Repair Mode.
//
// Each dm_fix_plan_* function looks at the volume as it is now and plans
// the change in a dm_changeset; nothing is written here. repair.c writes the
// plan with an undo journal, verification and automatic rollback, and the
// caller checks the result with the matching dm_fix_check_* function.
//
//   fix_fat_copies.c      copies of the FAT that differ
//   fix_fat_marks.c       "not safely removed", the noted free space, the
//                         spare copy of the boot sector
//   fix_lost_clusters.c   space that belongs to no file
//   fix_twin_file.c       a file that exists twice, and one of them is bad
//
// Every planner refuses (returns false and explains why) when the volume is
// in a state it was not designed for: DS Medic only makes small, well
// understood fixes and leaves anything else to a PC disk checker or a NAND
// backup.
// SPDX-License-Identifier: MIT
#ifndef DM_FATFIX_H
#define DM_FATFIX_H

#include "dm_fat.h"
#include "repair.h"

// Structural problems in a check result that DS Medic cannot repair
// (cross-links, broken or looping chains, unreadable folders, bad entries,
// files shorter than their size). Lost clusters are not counted.
uint32_t dm_chk_errors(const dm_chk_result *r);

// FAT copies: picks the copy that gives the more consistent file system
// (copy 0 when both are equal) and plans copying it over the other copies.
// *src receives the chosen copy, *nsec the number of differing sectors and
// *src_errors the structural errors seen through the chosen copy (pass it
// to dm_fix_check_fat_sync).
bool dm_fix_plan_fat_sync(dm_fat *v, dm_changeset *cs, int *src, uint32_t *nsec, uint32_t *src_errors,
                          dm_progress_fn cb, void *ctx, char *why, size_t wl);
bool dm_fix_check_fat_sync(dm_fat *v, uint32_t errors_before, char *why, size_t wl);

// "Not safely removed": sets the clean-shutdown bit in FAT[1] of every copy.
// Refused while the file system has structural errors. The separate "disk
// errors" bit is left alone: it is a real warning.
bool dm_fix_plan_dirty(dm_fat *v, dm_changeset *cs, dm_progress_fn cb, void *ctx, char *why, size_t wl);
bool dm_fix_check_dirty(dm_fat *v, char *why, size_t wl);

// FAT32 FSInfo sector with a bad signature: rebuilt with a counted free
// cluster total.
bool dm_fix_plan_fsinfo(dm_fat *v, dm_changeset *cs, char *why, size_t wl);
bool dm_fix_check_fsinfo(dm_fat *v, char *why, size_t wl);

// FAT32 backup boot sector that differs: the primary is copied over it.
bool dm_fix_plan_backup_boot(dm_fat *v, dm_changeset *cs, char *why, size_t wl);
bool dm_fix_check_backup_boot(dm_fat *v, char *why, size_t wl);

// Lost clusters (allocated, used by no file): marked free in every copy.
// Needs identical FAT copies and no other structural error.
bool dm_fix_plan_lost(dm_fat *v, dm_changeset *cs, uint32_t *freed, dm_progress_fn cb, void *ctx, char *why,
                      size_t wl);
bool dm_fix_check_lost(dm_fat *v, char *why, size_t wl);

// A missing or blank settings file of the DSi, which has them twice
// (TWLCFG0.dat and TWLCFG1.dat): the good twin's contents are copied
// into the damaged file, or a new file is created next to it.
bool dm_fix_plan_twin(dm_fat *v, dm_changeset *cs, const char *path, const char *twin, bool *creates, char *why,
                      size_t wl);
bool dm_fix_check_twin(dm_fat *v, const char *path, const char *twin, char *why, size_t wl);

#endif // DM_FATFIX_H
