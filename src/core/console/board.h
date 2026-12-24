// DS Medic - which model this is, which motherboard it has and when it was made.
// SPDX-License-Identifier: MIT
#ifndef DM_BOARD_H
#define DM_BOARD_H

#include "console.h"

typedef enum
{
    DM_SURE_UNKNOWN = 0, // it cannot be told
    DM_SURE_GUESS,       // from a date only
    DM_SURE_LIKELY,      // from a chip on the board
} dm_sureness;

typedef struct
{
    char model[40];      // "Nintendo DSi XL"
    char short_name[12]; // "DSi XL"
    char model_no[12];   // "UTL-001"
    bool model_sure;     // model and short_name may replace the console's name
    bool model_guess;    // a 3DS: the model is only a guess
    bool xl;
    char board[40];      // "C/UTL-CPU-01"
    dm_sureness sure;    // how sure the board's name is
    char why[160];       // what it goes by
    char chip[16];       // the main chip: "CPU TWL A"
    char wifi[24];       // the Wi-Fi card: "DWM-W024 or J27H020"
    char made[40];       // "2009-02-13 (factory log)"
} dm_board_info;

const char *dm_sureness_name(dm_sureness s);

// serial: the DSi's serial number. made: the day of its last test in the
// factory, "2009-02-13". Both come from the NAND and may be NULL or "".
void dm_board_guess(const dm_console *c, const dm_fw_info *fw, const dm_hwinfo *hw, const char *serial,
                    const char *made, dm_board_info *out);

// Puts a sure model name (DSi or DSi XL) into the console's name.
void dm_console_refine(dm_console *c, const dm_board_info *b);

void dm_board_describe(const dm_board_info *b, dm_section *s);

#endif // DM_BOARD_H
