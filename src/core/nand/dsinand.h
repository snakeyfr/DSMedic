// DS Medic - DSi NAND (eMMC) health analysis.
//
// Works on the decrypted sector view of the NAND (libnds decrypts with the
// console's AES keys on real hardware; the host tests use a plain image).
// Strictly read-only.
//
//   dsinand.c         the check: partition table, both partitions, then
//   dsinand_files.c   the system's own files, and
//   dsinand_titles.c  the installed titles
//   dsinand_report.c  what was found, in words
//
// Where the facts are from: GBATEK ("DSi SD/MMC Filesystem", "DSi SD/MMC
// Firmware ..."), and what the DSi's own menu does with a damaged copy of its
// files, tried out one by one in an emulator (System Menu 1.4.2).
//
// How the Unlaunch jailbreak is installed, so that nobody is told that it is
// damage:
//   https://problemkaputt.de/unlaunch.htm (the first installer: appends
//     Unlaunch to the title.tmd of the System Menu)
//   https://github.com/edo9300/unlaunch-installer (the one that dsi.cfw.guide
//     recommends: Unlaunch gets the folder of the backup launcher, HNAA, and
//     one byte of the System Menu's title.tmd is changed, so that the DSi
//     starts the backup)
//   https://github.com/Epicpkmn11/NTM (homebrew titles: a title.tmd without
//     Nintendo's signature, and no ticket)
// Both kinds of installs were tried out in the same emulator too.
// SPDX-License-Identifier: MIT
#ifndef DM_DSINAND_H
#define DM_DSINAND_H

#include "dm_common.h"
#include "dm_fat.h"
#include "dsi_certs.h"
#include "report.h"

#define DM_NAND_MAX_TITLES 64

// What the DSi does without one of its files or titles.
typedef enum
{
    DM_NEED_NONE,     // nothing that anyone would notice
    DM_NEED_SETTINGS, // one of the two settings files: it goes on with the other one and writes both anew
    DM_NEED_PROGRAMS, // its own menu starts, but System Settings and other programs in it stop with an error
    DM_NEED_START,    // its own menu does not start
} dm_need;

typedef struct
{
    uint32_t tid_high, tid_low;
    char name[28];
    uint16_t version;
    uint16_t num_contents;
    uint32_t tmd_size;
    bool tmd_ok;          // parsed, title ID matches folder
    bool homebrew;        // its title.tmd has no signature: made by a homebrew tool
    bool backup;          // the backup launcher's folder, where the newer Unlaunch installer puts Unlaunch
    bool in_tmd;          // the title.tmd itself holds the program: Unlaunch, or another one
    bool marked;          // that installer changed the title ID in the System Menu's title.tmd
    bool content_present; // boot content file exists
    bool size_ok;
    bool hash_checked;
    bool hash_ok;
    bool read_error;
    uint64_t content_size; // from TMD
    uint32_t file_size;    // actual
    bool ticket_missing;   // a program without its ticket: the DSi's own menu does not start it
    bool is_system;        // came with the console
} dm_title;

typedef struct
{
    bool installed;   // it starts when the DSi is switched on
    bool kept;        // uninstalled, but its copy is still in the backup launcher's folder
    bool unprotected; // it is in a title.tmd that is not read-only
    char version[8];  // "2.0", "" = not known
} dm_unlaunch;

typedef enum
{
    DM_FILE_GOOD,
    DM_FILE_MISSING,
    DM_FILE_BLANK,   // starts with nothing but 00 or FF: erased
    DM_FILE_DAMAGED, // its checksum or its layout is wrong
    DM_FILE_PARTLY,  // the same, but nothing needs the damaged part
} dm_file_state;

typedef struct
{
    const char *path;
    dm_need need;
    dm_file_state state;
    uint32_t size;
} dm_sysfile;

// Does something on the DSi not work because of this file?
static inline bool dm_sysfile_bad(const dm_sysfile *f)
{
    return f->need != DM_NEED_NONE && f->state != DM_FILE_GOOD && f->state != DM_FILE_PARTLY;
}

typedef struct
{
    // input
    const dm_blockdev *bd;  // decrypted NAND view
    uint32_t total_sectors;
    bool is_3ds;            // NCSD header found in raw sector 0
    // MBR
    dm_mbr mbr;
    bool mbr_ok;
    bool mbr_layout_ok;     // partitions 0/1 match the DSi layout
    bool boot_code_zero;
    // partitions
    dm_fat main, photo;
    int main_rc, photo_rc;
    bool no_memory; // too little for the check: it stopped
    dm_fat_usage main_usage, photo_usage;
    bool main_usage_ok, photo_usage_ok;
    dm_chk_result main_chk, photo_chk;
    bool main_chk_ran, photo_chk_ran;
    int32_t main_fatdiff, photo_fatdiff;
    // HWINFO
    bool hwinfo_ok;
    uint8_t region;
    char serial[13];
    uint32_t launcher_tid; // low word (484E41xx)
    char region_letter;
    char sysver[16]; // System Menu version from the Version Data title ("1.4.5U"), "" = unknown
    // system files
    dm_sysfile sys[12];
    int nsys;
    dm_certs certs;
    bool devkp_present;
    uint32_t devkp_size;
    char made[11]; // the day of the last test in the factory, "2009-02-13", "" = not known
    uint32_t sysmenu_log_size;
    uint32_t sysmenu_log_lines;
    char sysmenu_log_last[64];
    // titles
    dm_title titles[DM_NAND_MAX_TITLES];
    int ntitles;
    int n_dsiware;
    int n_system;
    int launcher;  // which title is the console's own System Menu, -1 = none
    int backup;    // which one is the backup launcher's folder, -1 = none
    bool backup_stops_menu; // System Menu 1.4.2 does not start next to that folder
    uint32_t gone; // built-in titles that are not there, a bit each: see dm_nand_builtin()
    dm_unlaunch unl;
    // photos
    uint32_t photo_count;
} dm_nand;

typedef struct
{
    bool verify_hashes;    // SHA-1 of title contents
    bool include_dsiware;  // hash user titles too (slower)
    bool run_chkdsk;
    bool compare_fats;
    dm_progress_fn cb;
    void *ctx;
} dm_nand_opts;

// Runs the full analysis; returns false only if cancelled.
bool dm_nand_analyze(dm_nand *n, const dm_blockdev *dec, const uint8_t *raw_sector0, const dm_nand_opts *o);
void dm_nand_report(const dm_nand *n, dm_section *health, dm_section *info, bool privacy);

const char *dm_title_name(uint32_t tid_high, uint32_t tid_low, char *buf, size_t len);
// What is wrong with a title: "content missing", for example. NULL = nothing.
// half = it is there, but the DSi cannot even read what it is.
const char *dm_title_problem(const dm_title *t, bool *half);
// The titles that every DSi comes with: name and need of number i, or NULL
// after the last one.
const char *dm_nand_builtin(int i, dm_need *need);

// The start of a title.tmd (GBATEK, "Title metadata").
typedef struct
{
    bool has_signature;
    uint32_t tid_high, tid_low;
    uint16_t version, num_contents;
    uint32_t content_id;
    uint64_t content_size;
    uint8_t sha1[20];
} dm_tmd;
bool dm_tmd_parse(const uint8_t *file, uint32_t size, dm_tmd *out);
// Is there a program behind the first 520 bytes of this title.tmd, and is it
// Unlaunch? version = "2.0", "" when it is not a known one.
bool dm_tmd_program(const uint8_t *file, uint32_t size, bool *unlaunch, char version[8]);

// How many sectors a copy of the NAND needs. The chips in a DSi have 240 or
// 245.5 MB; of any other one (replaced, or an emulator's) only the part up to
// the end of the last partition is used.
uint32_t dm_nand_used(const dm_blockdev *dec);

// Quick identity read (no full check): serial number, region, System Menu
// version, when it was made, and the language and favourite colour chosen in
// System Settings. Mounts the system partition read-only.
typedef struct
{
    bool hwinfo_ok;
    char serial[13];
    uint8_t region;
    uint32_t launcher_tid;
    char sysver[16];
    char made[11];    // as in dm_nand
    bool settings_ok; // the console's own settings (TWLCFG0.dat):
    uint8_t language; // as in firmware.h, 0..7
    uint8_t color;    // the favourite colour, 0..15
} dm_nand_ident;
bool dm_nand_identity(const dm_blockdev *dec, dm_nand_ident *out);
// Is this a good settings file of a DSi (TWLCFG0.dat or TWLCFG1.dat)?
bool dm_dsi_settings_ok(const uint8_t *file, uint32_t size);

// Finds a file in the root folder of a NARC (Nitro archive): offset and
// length inside the buffer.
bool dm_narc_find(const uint8_t *narc, uint32_t size, const char *name, uint32_t *off, uint32_t *len);
// Version Data content (title 0003000F-484E4Cxx: RSA signature + NARC):
// reads version.bin, e.g. "1.4.5U". major/minor may be NULL.
bool dm_verdata_parse(const uint8_t *app, uint32_t size, char *out, size_t outlen, int *major, int *minor);

// Expected DSi partition layout (sector numbers).
#define DM_DSI_P0_LBA 0x877u
#define DM_DSI_P0_SIZE 0x66F89u
#define DM_DSI_P1_LBA 0x6784Du
#define DM_DSI_P1_SIZE 0x105B3u
// The partition table and the program that starts the DSi end here.
#define DM_DSI_BOOT_END 0x274u
// The two sizes of a DSi's NAND chip: 240 MB and 245.5 MB.
#define DM_DSI_NAND_240 0x78000u
#define DM_DSI_NAND_245 0x7AC00u

#endif // DM_DSINAND_H
