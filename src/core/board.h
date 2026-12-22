// DS Medic - motherboard revision and exact model, worked out from clues the
// console gives away: the Wi-Fi module byte in the firmware flash, the first
// letter of the serial number, the power chip, the firmware build date and the
// NAND chip's date. Software cannot read the name printed on the board, so
// every answer says how sure it is.
// SPDX-License-Identifier: MIT
#ifndef DM_BOARD_H
#define DM_BOARD_H

#include "console.h"

typedef enum
{
    DM_SURE_UNKNOWN = 0, // not enough clues
    DM_SURE_GUESS,       // a best guess from indirect clues
    DM_SURE_LIKELY,      // the clues match what is known about these consoles
    DM_SURE_YES,         // read straight from the console
} dm_sureness;

#define DM_BOARD_CLUES 8

typedef struct
{
    char model[40];      // "Nintendo DSi XL"
    char short_name[12]; // "DSi XL"
    char model_no[12];   // "UTL-001"
    char board[40];      // "C/UTL-CPU-01"
    char board_note[48]; // "2nd of 2: RevA"
    char made[32];       // when consoles with this board were made
    char chip[24];       // main chip: "CPU TWL A"
    char parts[96];      // other chips it usually has
    char wifi[32];       // "DWM-W024 (AR6013)"
    dm_sureness sure;    // how sure the board answer is
    bool model_sure;     // model and short_name may replace the console's name
    bool model_guess;    // model is only a best guess (shown as one)
    bool xl;             // DSi XL
    int nclues;
    char clue[DM_BOARD_CLUES][80];
} dm_board_info;

const char *dm_sureness_name(dm_sureness s);

// serial: the DSi serial number from the NAND, or NULL when unknown.
void dm_board_guess(const dm_console *c, const dm_fw_info *fw, const dm_hwinfo *hw, const char *serial,
                    dm_board_info *out);

// Puts a sure model name (DSi or DSi XL, ...) into the console's name.
void dm_console_refine(dm_console *c, const dm_board_info *b);

// "Model number", "Motherboard", "Revision", "Made", "Main chip", "Wi-Fi
// module", "How sure" and the clues.
void dm_board_describe(const dm_board_info *b, dm_section *s);

#endif // DM_BOARD_H
