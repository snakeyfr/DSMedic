// DS Medic - the undo journal's file: a head of one sector, a table of the
// sectors, then each of them twice, as it was and as it will be. repair.h has
// what the app uses; this is for journal.c and repair.c.
// SPDX-License-Identifier: MIT
#ifndef DM_JOURNAL_H
#define DM_JOURNAL_H

#include "repair.h"

#define J_MAGIC "DSMEDIC-UNDO-01"
#define J_VERSION 1u
#define J_SLOT_ORIG(i) ((1u + DM_J_TABLE_SECTORS + 2u * (i)) * 512u)
#define J_SLOT_NEW(i) ((1u + DM_J_TABLE_SECTORS + 2u * (i) + 1u) * 512u)

bool dm_j_read(const dm_jstore *js, uint32_t off, void *buf, uint32_t len);
bool dm_j_write(const dm_jstore *js, uint32_t off, const void *buf, uint32_t len);
void dm_j_head_make(uint8_t h[512], const dm_jinfo *i, uint32_t table_crc);
bool dm_j_head_read(const uint8_t h[512], dm_jinfo *i, uint32_t *table_crc);

#endif // DM_JOURNAL_H
