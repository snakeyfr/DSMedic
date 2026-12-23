// DS Medic - what the parts of the NAND check (dsinand*.c) share.
// SPDX-License-Identifier: MIT
#ifndef DM_DSINAND_PARTS_H
#define DM_DSINAND_PARTS_H

#include "dsinand.h"

// Shows the progress; false = stopped by the user.
bool nand_progress(const dm_nand_opts *o, int pct, const char *what);
// Reads the start of a file, at most cap bytes; size = the whole file's size.
bool nand_read_start(dm_fat *v, const char *path, uint8_t *buf, uint32_t cap, uint32_t *size);

// The system's own files and the installed titles, for dm_nand_analyze().
// false = stopped by the user.
bool nand_check_files(dm_nand *n, const dm_nand_opts *o);
bool nand_check_titles(dm_nand *n, const dm_nand_opts *o);

// The System Menu's version from the Version Data title, "" when there is
// none. launcher_tid = the console's own launcher, 0 = not known.
void nand_system_version(dm_fat *v, uint32_t launcher_tid, char *out, size_t len);

#endif // DM_DSINAND_PARTS_H
