// DS Medic - read-only MBR + FAT12/16/32 reader with a consistency checker.
//
// Used to inspect the DSi NAND (after decryption by libnds), the DSi SD
// card and flashcart SD cards at sector level, independently of the
// filesystem driver the app itself uses. This reader never writes; the
// Repair Mode plans its changes in core/repair/fix_*.c and writes them with
// core/repair/repair.c.
//
//   mbr.c          the partition table
//   fat_mount.c    opens a file system
//   fat_table.c    the FAT: which cluster comes after which one
//   fat_folder.c   folders, and finding a file by its path
//   fat_read.c     reading files
//   fat_state.c    what the file system says about itself
//   fat_check.c    checks everything, like chkdsk
//   fat_report.c   what was found, as lines of a result
// SPDX-License-Identifier: MIT
#ifndef DM_DM_FAT_H
#define DM_DM_FAT_H

#include "dm_common.h"
#include "report.h"

typedef struct
{
    uint8_t status;
    uint8_t type;
    uint8_t chs_start[3];
    uint8_t chs_end[3];
    uint32_t lba;
    uint32_t sectors;
} dm_mbr_part;

typedef struct
{
    bool sig_ok; // 55 AA
    uint32_t disk_sig;
    dm_mbr_part p[4];
    int nparts; // non-empty entries
} dm_mbr;

bool dm_mbr_parse(const uint8_t sec[512], dm_mbr *out);
const char *dm_part_type_name(uint8_t type);
// True when sector 0 looks like a FAT boot sector (no partition table).
bool dm_is_vbr(const uint8_t sec[512]);

typedef enum
{
    DM_FS_NONE = 0,
    DM_FS_FAT12 = 12,
    DM_FS_FAT16 = 16,
    DM_FS_FAT32 = 32,
    DM_FS_EXFAT = 64,
    DM_FS_NTFS = 65,
} dm_fs_type;

enum
{
    DM_FAT_OK = 0,
    DM_FAT_E_IO = -1,
    DM_FAT_E_NOFS = -2,
    DM_FAT_E_EXFAT = -3,
    DM_FAT_E_BPB = -4,
    DM_FAT_E_NTFS = -5,
};

#define DM_FAT_CACHE_SECTORS 16
#define DM_FAT_EOC 0x0FFFFFFFu
#define DM_FAT_BAD 0x0FFFFFF7u
#define DM_FAT_ERR 0xFFFFFFFFu // read error

typedef struct
{
    const dm_blockdev *bd;
    uint32_t part_lba;
    uint32_t part_sectors;
    dm_fs_type type;
    // BPB
    char oem[9];
    uint16_t bytes_per_sector;
    uint8_t sec_per_clus;
    uint16_t reserved;
    uint8_t num_fats;
    uint16_t root_entries;
    uint32_t total_sectors;
    uint8_t media;
    uint32_t fat_size;
    uint16_t sec_per_track, heads;
    uint32_t hidden;
    uint32_t root_cluster;
    uint16_t fsinfo_sector, backup_boot;
    uint8_t boot_flags; // marks that Linux and Windows NT leave in the boot sector
    uint16_t ext_flags;
    uint8_t boot_sig;
    uint32_t vol_id;
    char label[12];
    char fstype[9];
    bool vbr_sig_ok;
    bool type_mismatch; // laid out like FAT32, but with too few clusters for it
    // derived
    uint32_t fat_lba;   // relative to device
    uint32_t root_lba;  // FAT12/16 fixed root
    uint32_t root_sectors;
    uint32_t data_lba;
    uint32_t num_clusters; // data clusters (valid numbers 2..num_clusters+1)
    uint32_t cluster_bytes;
    // FAT cache (DM_FAT_CACHE_SECTORS consecutive FAT sectors)
    uint32_t cache_lba;
    uint32_t cache_n;
    bool cache_valid;
    uint8_t cache[DM_FAT_CACHE_SECTORS * 512];
    uint32_t io_errors;
    // The copy of the FAT that dm_fat_follow() reads: 0, or the next one when that could not be read.
    uint8_t active_copy;
    bool one_copy; // stay with active_copy: a repair looks at each of them alone
} dm_fat;

typedef struct
{
    char name[128];       // long name if present, else 8.3
    char short_name[13];
    uint8_t attr;
    uint32_t cluster;
    uint32_t size;
    uint16_t wdate, wtime;
    uint32_t ent_lba; // where the 32-byte short entry is stored
    uint16_t ent_off; // byte offset inside that sector
} dm_fat_dirent;

typedef struct
{
    dm_fat *v;
    bool fixed_root;
    uint32_t cluster;   // current cluster (chain mode)
    uint32_t sector;    // sector index within cluster / root region
    uint32_t index;     // entry index within sector
    uint32_t visited;   // clusters visited (loop guard)
    bool done;
    bool error;
    uint8_t buf[512];
    uint32_t buf_lba;
    bool buf_valid;
    // LFN assembly
    uint16_t lfn[260];
    uint8_t lfn_csum;
    int lfn_count;
} dm_fat_dir;

#define DM_ATTR_RO 0x01
#define DM_ATTR_HIDDEN 0x02
#define DM_ATTR_SYSTEM 0x04
#define DM_ATTR_VOLUME 0x08
#define DM_ATTR_DIR 0x10
#define DM_ATTR_ARCHIVE 0x20
#define DM_ATTR_LFN 0x0F

int dm_fat_mount(dm_fat *v, const dm_blockdev *bd, uint32_t part_lba, uint32_t part_sectors);
// The partition that homebrew would use: the first one with FAT. index gets its
// number, -1 if there is none at all.
int dm_fat_mount_first(dm_fat *v, const dm_blockdev *bd, const dm_mbr *m, int *index);
// The same for a whole card: with or without a partition table.
int dm_fat_mount_auto(dm_fat *v, const dm_blockdev *bd, dm_mbr *mbr_out);
const char *dm_fs_name(dm_fs_type t);

static inline bool dm_fat_clus_ok(const dm_fat *v, uint32_t c)
{
    return c >= 2 && c < v->num_clusters + 2;
}
static inline uint32_t dm_fat_clus_lba(const dm_fat *v, uint32_t c)
{
    return v->data_lba + (c - 2) * v->sec_per_clus;
}
// Forget cached FAT sectors (after the device was written).
static inline void dm_fat_drop_cache(dm_fat *v)
{
    v->cache_valid = false;
}

// FAT entry for a cluster, normalised to FAT32 values (EOC = DM_FAT_EOC,
// bad = DM_FAT_BAD). copy selects the FAT copy. DM_FAT_ERR on read error.
uint32_t dm_fat_next(dm_fat *v, uint32_t cluster, int copy);
// The same, to follow a file from cluster to cluster. When the FAT cannot be read there, the next copy takes over, which
// is what the copies are for (Microsoft, FAT32 File System Specification, "BPB_NumFATs"), and stays in use.
uint32_t dm_fat_follow(dm_fat *v, uint32_t cluster);
static inline bool dm_fat_is_eoc(uint32_t n)
{
    return n >= 0x0FFFFFF8u && n != DM_FAT_ERR;
}

bool dm_fat_opendir(dm_fat *v, uint32_t cluster, dm_fat_dir *d); // cluster 0 = root
// Returns 1 for an entry, 0 at the end, -1 on error. Skips volume labels
// and deleted entries; returns "." and ".." entries.
int dm_fat_readdir(dm_fat_dir *d, dm_fat_dirent *e);
bool dm_fat_lookup(dm_fat *v, const char *path, dm_fat_dirent *out);
// Reads up to len bytes at offset; returns bytes read or -1 on error.
int32_t dm_fat_read(dm_fat *v, const dm_fat_dirent *f, uint32_t offset, void *buf, uint32_t len);

// Sequential reader (keeps its place in the cluster chain). Where a sector cannot be read, it returns what comes
// before it, and -1 from then on.
typedef struct
{
    dm_fat *v;
    uint32_t cluster;
    uint32_t pos;
    uint32_t size;
    bool error;
} dm_fat_file;

void dm_fat_fopen(dm_fat *v, const dm_fat_dirent *e, dm_fat_file *f);
int32_t dm_fat_fread(dm_fat_file *f, void *buf, uint32_t len);

typedef bool (*dm_progress_fn)(void *ctx, int percent, const char *what); // return false to cancel

typedef struct
{
    uint32_t free_clusters;
    uint32_t used_clusters;
    uint32_t bad_clusters;
    uint32_t reserved_clusters; // invalid values in FAT
    bool cancelled;
    bool io_error;
} dm_fat_usage;

bool dm_fat_count(dm_fat *v, dm_fat_usage *u, dm_progress_fn cb, void *ctx);

typedef struct
{
    bool present;
    bool sig_ok;
    uint32_t free_count;
    uint32_t next_free;
} dm_fsinfo;

bool dm_fat_fsinfo(dm_fat *v, dm_fsinfo *fi);
// Was it removed properly, and has no computer noted read or write errors?
// Returns false if that could not be read.
bool dm_fat_dirty_flags(dm_fat *v, bool *clean, bool *no_errors);
// Number of differing sectors between FAT copy 0 and copy n (-1 on error).
#define DM_FATCMP_STOPPED (-2) // cb returned false
int32_t dm_fat_compare_copies(dm_fat *v, int copy, dm_progress_fn cb, void *ctx);
// Does the backup boot sector of a FAT32 volume match the first one?
int dm_fat_backup_boot_ok(dm_fat *v); // 1 ok, 0 mismatch, -1 n/a

typedef struct
{
    uint32_t files, dirs;
    uint32_t cross_links;
    uint32_t bad_chains;      // chain hits free/reserved/out-of-range
    uint32_t loops;
    uint32_t size_mismatch;   // chain shorter than file size
    uint32_t size_overalloc;  // chain longer than needed
    uint32_t bad_entries;     // invalid names/clusters in entries
    uint32_t lost_clusters;   // allocated but unreferenced
    uint32_t lost_chains;
    uint32_t bad_clusters;    // marked bad in FAT
    uint32_t dir_errors;      // unreadable directories
    uint32_t max_depth;
    bool lost_checked;        // bitmap fit in memory
    bool truncated;           // hit limits
    bool cancelled;
    bool no_memory;           // nothing was checked
    char first_problem[96];
} dm_chk_result;

typedef struct
{
    uint32_t max_dirs;    // 0 = default 8192
    uint32_t max_entries; // 0 = default 200000
    uint32_t max_bitmap;  // bytes, 0 = default 1 MB
    dm_progress_fn cb;
    void *ctx;
    // If set and the whole volume was walked, receives the bitmap of the
    // clusters referenced by files and folders (bit c = cluster c). The
    // caller frees it. Left NULL when the walk was incomplete.
    uint8_t **keep_refmap;
} dm_chk_opts;

bool dm_fat_check(dm_fat *v, const dm_chk_opts *o, dm_chk_result *r);

// As lines of a result.
void dm_fat_describe(dm_fat *v, dm_section *s);
void dm_chk_report(const dm_chk_result *r, dm_section *s);

#endif // DM_FAT_H
