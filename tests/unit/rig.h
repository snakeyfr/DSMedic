// DS Medic - unit tests of the repairs: a test image that keeps its changes in memory, with faults to order (writes that
// fail, store wrong data, or are cut off by a power failure), and the undo journal next to it.
// SPDX-License-Identifier: MIT
#ifndef RIG_H
#define RIG_H

#include "dm_fat.h"
#include "repair.h"
#include "tt.h"

#define MAXF 8

typedef struct
{
    dm_blockdev base;
    uint32_t *lba;
    uint8_t *data;
    uint32_t n, cap;
    uint32_t writes; // sector writes so far (attempts included)
    // faults
    uint32_t fail_lba[MAXF]; // writes to these sectors fail...
    int nfail;
    uint32_t fail_from;    // ...from this write number on (0 = always)
    uint32_t corrupt_lba;  // the next corrupt_left writes to this sector store damaged data
    uint32_t corrupt_left;
    uint32_t cut_at; // the power fails during this write number...
    bool tear;       // ...which then lands only half
    bool dead;       // no power: every access fails
} cow_dev;

// An image, its copy-on-write view and an undo journal in memory. The
// journal shares the power with the device.
typedef struct
{
    tt_img img;
    cow_dev cow;
    dm_blockdev bd;
    uint8_t *jmem;
    uint32_t jwrites, jcut_at;
    dm_jstore js;
} rig;

bool cow_read(void *ctx, uint32_t sector, uint32_t count, void *buf);
void cow_store(cow_dev *c, uint32_t lba, const uint8_t *d);
bool rig_open(rig *r, const char *name, bool ram);
void rig_close(rig *r);
// Throws away every change and the journal: the image as it was.
void rig_reset(rig *r);
void rig_power_on(rig *r);
// The device holds exactly the original image.
bool rig_pristine(rig *r);
uint32_t rig_jstate(rig *r);
void rig_poke(rig *r, uint32_t lba, uint32_t off, const void *p, uint32_t len);
// Writes a change set straight to the device (another device changed it).
void rig_commit_raw(rig *r, dm_changeset *cs);
dm_tx_result rig_apply(rig *r, const dm_changeset *cs, const dm_fat *v, uint32_t device, dm_tx_report *rep);
dm_tx_result rig_undo(rig *r, dm_tx_report *rep);
dm_fat *rig_mount(rig *r, uint32_t lba, uint32_t sectors);
dm_fat *rig_remount(rig *r, dm_fat *v);
// Plans a change of each sector in secs[] (some bytes flipped).
void rig_plan(rig *r, dm_changeset *cs, const uint32_t *secs, int n);
bool rig_holds_plan(rig *r, const dm_changeset *cs);

#endif
