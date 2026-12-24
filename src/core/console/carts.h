// DS Medic - NDS/GBA ROM headers, DLDI driver info, setup file checks.
// SPDX-License-Identifier: MIT
#ifndef DM_CARTS_H
#define DM_CARTS_H

#include "dm_common.h"
#include "report.h"
#include "storage.h"

typedef struct
{
    bool valid;
    char title[13];
    char gamecode[5];
    char maker[3];
    uint8_t unitcode;
    uint8_t region;
    uint8_t version;
    uint32_t rom_size;    // used size (0x80)
    uint8_t capacity;     // 0x14: 128KB << n
    uint16_t hdr_crc_stored, hdr_crc_calc;
    bool hdr_crc_ok;
    uint16_t logo_crc;
    bool logo_crc_ok;
    uint32_t arm9_size, arm7_size;
    bool homebrew;
} dm_nds_header;

bool dm_nds_header_parse(const uint8_t *h, uint32_t len, dm_nds_header *o);
const char *dm_unitcode_name(uint8_t u);

typedef struct
{
    bool present;
    char title[13];
    char gamecode[5];
    char maker[3];
    uint8_t version;
    bool fixed_ok;      // 0xB2 == 0x96
    bool checksum_ok;   // complement check
    uint8_t checksum_stored, checksum_calc;
} dm_gba_header;

bool dm_gba_header_parse(const uint8_t *h, dm_gba_header *o); // h: 0xC0 bytes from 0x08000000

typedef struct
{
    bool present; // there is a place for a driver: every program has one, with an empty driver in it
    char name[48];
    char io_type[5];
    uint8_t version;
    uint8_t driver_size_log2, alloc_size_log2;
    uint32_t features;
} dm_dldi_info;

// Whether a flashcart's driver was put there, by the card's menu or by TWiLight Menu++.
bool dm_dldi_patched(const dm_dldi_info *d);
void dm_dldi_describe(const dm_dldi_info *d, dm_section *s);

// Minimal file access used by the setup checks (stdio on the DS, FAT image
// in the host tests). Paths are relative to the card root, e.g. "/_pico".
typedef struct
{
    bool (*stat)(void *ctx, const char *path, uint32_t *size, bool *is_dir);
    int32_t (*read)(void *ctx, const char *path, uint32_t off, void *buf, uint32_t len);
    bool (*list)(void *ctx, const char *dir, int idx, char *name, size_t namelen, uint32_t *size, bool *is_dir);
    void *ctx;
    bool (*hidden)(void *ctx, const char *path); // it has the "Hidden" mark; can be NULL
} dm_vfs;

typedef struct
{
    dm_target target;
    bool unlaunch_installed; // from the NAND scan (TWL)
    bool nand_known;
    bool dsi_mode;
    bool dsi_family;         // DSi/3DS console, also when running in DS mode
    bool is_3ds;
    bool on_dspico;          // DS Medic was started from a DSpico
} dm_setup_opts;

void dm_setup_check(const dm_vfs *fs, const dm_setup_opts *o, dm_section *s);
// The files of TWiLight Menu++ on a flashcart that has it (it runs DS games there without nds-bootstrap).
void dm_twlm_on_flashcart(const dm_vfs *fs, dm_section *s);

#endif // DM_CARTS_H
