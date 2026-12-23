// DS Medic - File Check: the checksums of a file, to compare it with the one
// of a download, and what tells that a file is damaged: nothing in it, or an
// .nds file that ends before its header says it does.
// SPDX-License-Identifier: MIT
#ifndef DM_FILECHECK_H
#define DM_FILECHECK_H

#include "dm_common.h"
#include "hash.h"
#include "report.h"

typedef struct
{
    uint32_t size, crc32;
    uint8_t sha1[20], sha256[32];
    uint8_t head[0x220]; // how the file starts
    bool one_byte;       // every byte is the same one, head[0]
    dm_sha1_ctx s1;
    dm_sha256_ctx s256;
} dm_filesum;

void dm_filesum_init(dm_filesum *f);
void dm_filesum_add(dm_filesum *f, const void *data, size_t len);
void dm_filesum_end(dm_filesum *f);

// Adds what was found to a section. name: with its ending (".nds"). same: an
// earlier file with the same bytes, or NULL.
void dm_filesum_report(const dm_filesum *f, const char *name, const char *same, dm_section *s);
// The same in a few lines, for a QR code. Returns the length.
size_t dm_filesum_text(const dm_filesum *f, const char *name, char *out, size_t len);
// How long a DS program has to be, from its header (0x220 bytes): *run to run
// at all, *whole to be complete.
void dm_nds_length(const uint8_t *head, uint32_t *run, uint32_t *whole);

#endif // DM_FILECHECK_H
