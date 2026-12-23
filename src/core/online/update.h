// DS Medic - Check for Updates: the update list (update.txt) on the DS Medic
// server, and version numbers.
//
// update.txt (the public server's is server/content/update.txt; for a server
// of one's own, tools/make_update.py makes it from a release's .nds files):
//   [update]
//   version = 1.3.0              the newest version the server offers
//   date    = 2027-01-15         optional
//   test    = yes                only for testers so far (unlock.h)
//   notes   = What changed       one line each, up to 8 lines
//   [file]
//   edition = twl | dspico | flashcart   which build of DS Medic it is
//   file    = DSMedic_TWL.nds    on the server: <server>update/<file>
//   size    = 638976             bytes
//   sha1    = 40 hex digits
//
// The download is checked against the size and SHA-1 before it replaces
// anything, as Install Tools does; the old copy is kept as .bak.
// SPDX-License-Identifier: MIT
#ifndef DM_UPDATE_H
#define DM_UPDATE_H

#include "dm_common.h"

#define DM_UPDATE_NOTES 8
#define DM_UPDATE_FILES 4
#define DM_UPDATE_MAX_SIZE (16u * 1024u * 1024u)

typedef struct
{
    char edition[16]; // "twl", "dspico" or "flashcart"
    char file[64];
    uint32_t size;
    uint8_t sha1[20];
} dm_update_file;

typedef struct
{
    char version[16];
    char date[16];
    bool test; // a test version: not out for everyone yet
    char notes[DM_UPDATE_NOTES][100];
    int nnotes;
    dm_update_file files[DM_UPDATE_FILES];
    int nfiles;
    char error[80]; // why the list cannot be used, or what was wrong with a [file] block
} dm_update;

// Reads update.txt. false: error says what is wrong with it.
bool dm_update_parse(dm_update *u, const char *text, size_t len);
// The file of a build ("twl", "dspico" or "flashcart"), or NULL.
const dm_update_file *dm_update_file_for(const dm_update *u, const char *edition);
// A version number: 1 to 4 numbers (up to 4 digits each) between dots.
bool dm_version_ok(const char *v);
// Compares two version numbers: < 0, 0 or > 0. 1.10.0 is newer than 1.9.2,
// and 1.2 is the same as 1.2.0.
int dm_version_cmp(const char *a, const char *b);

#endif
