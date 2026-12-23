// DS Medic - flashcarts: which card DS Medic runs from (found by its DLDI
// driver), what that card can do, and the files its menu keeps on the card.
// SPDX-License-Identifier: MIT
#ifndef DM_FLASHCART_H
#define DM_FLASHCART_H

#include "carts.h"
#include "dm_common.h"

enum
{
    DM_FC_DSI_MODE = 1 << 0, // can start apps in DSi mode on a DSi (NAND, cameras, DSi SD)
    DM_FC_SLOT2 = 1 << 1,    // a GBA-slot (slot-2) device: DS and DS Lite only
    DM_FC_FLASH = 1 << 2,    // stores files on built-in flash memory, not a microSD card
};

typedef struct
{
    const char *name;  // "Acekard 2 / 2i (or a clone)"
    const char *io;    // DLDI io types of its drivers, '|' between them
    const char *match; // lowercase parts of the driver name that pick this model ('|'), NULL: io type alone
    const char *menu;  // the menu ("kernel") it usually runs, NULL if unknown
    const char *files; // files its menu keeps in the root ('|'; a folder ends in '/'), NULL if unknown
    uint8_t caps;      // DM_FC_*
} dm_fc_model;

typedef struct
{
    bool present;              // DS Medic runs from a flashcart
    const dm_fc_model *model;  // NULL: not in DS Medic's list
    char name[48];             // the model, or the driver's own name
    char driver[48];           // the driver's name
    char io[5];
    bool patched;              // a real driver, not the empty default one
    bool can_read, can_write;
    bool slot2;                // runs from the GBA slot
    bool dsi_mode;             // the card can start apps in DSi mode
    bool ds_only;              // set by the app: this is the Flashcart build, without what only a DSi has
} dm_flashcart;

// Known cards, in the order they are matched.
const dm_fc_model *dm_fc_models(int *count);

// The card DS Medic runs from, by its driver. from_sd: it runs from the DSi's
// own SD slot, so from no flashcart, also when one is inserted and TWiLight
// Menu++ gave DS Medic its driver.
void dm_flashcart_identify(const dm_dldi_info *d, bool from_sd, dm_flashcart *fc);

// What a feature needs from the card.
typedef enum
{
    DM_NEED_WRITE,   // saving files and repairing the card
    DM_NEED_DSI,     // DSi mode: the NAND, the cameras and the DSi's SD slot
    DM_NEED_SLOT2,   // a free GBA slot
} dm_fc_need;

// Why this card can't do something, ending with the cards that can ("Use a
// supported card: ..."); empty when it can. dsi: the console is a DSi.
// dsi_mode_now: DS Medic already runs in DSi mode and uses it.
bool dm_flashcart_cannot(const dm_flashcart *fc, dm_fc_need need, bool dsi, bool dsi_mode_now, char *why,
                         size_t len);

// The Setup Check part for any card: what was detected, the menu files that
// are present and what works with it. vfs may be NULL (no file checks).
void dm_flashcart_check(const dm_flashcart *fc, const dm_vfs *fs, bool dsi, bool dsi_mode_now, dm_section *s);

#endif // DM_FLASHCART_H
