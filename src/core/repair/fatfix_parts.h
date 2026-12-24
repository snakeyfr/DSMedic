// DS Medic - what the FAT repairs (fix_*.c) share.
// SPDX-License-Identifier: MIT
#ifndef DM_FATFIX_PARTS_H
#define DM_FATFIX_PARTS_H

#include "dsinand.h"
#include "fatfix.h"
#include "lang.h"

#include <stdio.h>

// Why a repair is not possible, for the screen.
#define WHY(...)                                \
    do                                          \
    {                                           \
        if (why && wl)                          \
            phrase(why, wl, __VA_ARGS__);       \
    } while (0)

bool fix_is_alloc(uint32_t n); // this entry of the FAT belongs to a file or folder
bool fix_copies_identical(dm_fat *v, char *why, size_t wl);
// Checks the whole file system as one copy of the FAT describes it.
bool fix_check_copy(dm_fat *v, int copy, dm_chk_result *r, uint8_t **refmap, dm_progress_fn cb, void *ctx);
bool fix_fsinfo_ok(const dm_fat *v); // the FSInfo sector is where it should be: a repair corrects the free space in it

#endif // DM_FATFIX_PARTS_H
