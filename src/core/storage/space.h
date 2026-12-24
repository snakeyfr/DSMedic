// DS Medic - Card Space: what takes how much room on the memory card. It
// reads the folders themselves and adds up the files in them.
// SPDX-License-Identifier: MIT
#ifndef DM_SPACE_H
#define DM_SPACE_H

#include "dm_common.h"
#include "dm_fat.h"

#define DM_SPACE_ITEMS 64 // of a folder, at most

typedef struct
{
    char name[128];
    bool dir;
    uint32_t cluster; // where it starts
    uint32_t files;   // how many are in it, also in the folders inside it
    uint64_t bytes;   // how much room they take: a file takes whole clusters
} dm_space_item;

typedef struct
{
    dm_space_item item[DM_SPACE_ITEMS]; // the biggest first
    int n;
    uint32_t more;   // smaller ones that found no place in the list
    uint32_t files;  // all of it together
    uint64_t bytes;
    bool incomplete; // a folder could not be read
} dm_space;

// What is in the folder that starts at this cluster, 0 for the card itself.
// False: stopped by cb.
bool dm_space_folder(dm_fat *v, uint32_t cluster, dm_progress_fn cb, void *ctx, dm_space *out);

#endif // DM_SPACE_H
