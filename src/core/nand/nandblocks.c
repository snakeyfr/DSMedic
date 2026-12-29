// DS Medic - reads the DSi's NAND block by block (see nandblocks.h).
// SPDX-License-Identifier: MIT
#include "nandblocks.h"

#include <stdlib.h>
#include <string.h>

#include "lang.h"

// ---------------------------------------------------------------------------
// what is where on the NAND

typedef enum
{
    PLACE_UNUSED,
    PLACE_START,   // the partition table and the program that starts the DSi
    PLACE_TABLE,   // a partition's first sector, its file tables and its top folder
    PLACE_CLUSTER, // room for files and folders
    PLACE_UNKNOWN, // in a partition that could not be opened
} place_kind;

typedef struct
{
    place_kind kind;
    bool photos;      // in the partition with the photos
    uint32_t cluster; // PLACE_CLUSTER: which one
    uint32_t end;     // the first sector behind it
} place;

static place place_in(const dm_fat *v, uint32_t sector)
{
    if (sector == v->part_lba)
        return (place){ PLACE_TABLE, false, 0, sector + 1 };
    if (sector < v->fat_lba)
        return (place){ PLACE_UNUSED, false, 0, v->fat_lba }; // reserved, with nothing in them
    if (sector < v->data_lba)
        return (place){ PLACE_TABLE, false, 0, v->data_lba };
    const uint32_t c = 2 + (sector - v->data_lba) / v->sec_per_clus;
    if (dm_fat_clus_ok(v, c))
        return (place){ PLACE_CLUSTER, false, c, dm_fat_clus_lba(v, c + 1) };
    return (place){ PLACE_UNUSED, false, 0, v->part_lba + v->part_sectors }; // too few sectors for another cluster
}

static place place_of(const dm_nand *n, uint32_t sector)
{
    if (sector < DM_DSI_BOOT_END)
        return (place){ PLACE_START, false, 0, DM_DSI_BOOT_END };
    uint32_t next = UINT32_MAX; // the partition that comes next
    for (int i = 0; i < 2; i++)
    {
        const bool photos = i == 1, open = (photos ? n->photo_rc : n->main_rc) == DM_FAT_OK;
        const dm_fat *v = photos ? &n->photo : &n->main;
        const uint32_t from = open ? v->part_lba : photos ? DM_DSI_P1_LBA : DM_DSI_P0_LBA;
        const uint32_t size = open ? v->part_sectors : photos ? DM_DSI_P1_SIZE : DM_DSI_P0_SIZE;
        if (sector < from)
            next = DM_MIN(next, from);
        else if (sector - from < size)
        {
            place p = open ? place_in(v, sector) : (place){ PLACE_UNKNOWN, false, 0, from + size };
            p.photos = photos;
            return p;
        }
    }
    return (place){ PLACE_UNUSED, false, 0, next };
}

// ---------------------------------------------------------------------------
// reading

// Sectors (16 KB): a bad block is read again in parts, to find out what is hit. A part that does not come takes a
// second, because the driver waits that long for the chip (2^24 clocks of its bus: SD_OPTION_DEFAULT_TIMINGS in libnds).
#define PART 32u
#define ODD 4u   // blocks in a row that fail although all their parts are fine: it must be something else
#define DEAD 4u  // bad blocks right at the start: the NAND does not answer

// A cluster that could not be read, and that is in use.
typedef struct
{
    dm_bad_block *block;
    uint32_t cluster;
    bool photos;
    bool found; // whose it is
} lost_cluster;

#define LOST_MAX (DM_BLOCKS_GIVE_UP * (DM_BLOCK_SECTORS / PART + 2))

typedef struct
{
    dm_blocks *b;
    dm_nand *n;
    dm_chip_read_fn read;
    dm_progress_fn cb;
    void *ctx;
    uint32_t sectors; // of the NAND
    uint8_t *buf;     // for one block
    uint32_t took;    // us that reading this block took so far
    uint32_t odd;     // how many blocks in a row failed, with all their parts fine
    lost_cluster lost[LOST_MAX];
    int nlost;
} job;

static bool go_on(job *k)
{
    dm_blocks *b = k->b;
    b->stopped = k->cb && !k->cb(k->ctx, (int)(b->done * 100 / b->total),
                                 b->bad ? "Bad blocks found, still reading..." : "Reading every block of the NAND...");
    return !b->stopped;
}

static bool came(job *k, uint32_t sector, uint32_t count, uint32_t *status)
{
    const uint64_t start = dm_time_us();
    *status = 0;
    const bool ok = k->read(sector, count, k->buf, status);
    k->took += (uint32_t)(dm_time_us() - start);
    return ok;
}

// All of the data came, and still the chip reports an error. A chip reads
// ahead, so it can mean a sector behind the last one. Read alone, each sector
// answers for itself. Linux does the same.
static bool each_alone(job *k, uint32_t sector, uint32_t count)
{
    uint32_t status;
    for (uint32_t i = 0; i < count; i++)
        if (!came(k, sector + i, 1, &status))
            return false;
    return true;
}

static dm_block_state read_part(job *k, uint32_t sector, uint32_t count, int tries, uint32_t *status)
{
    const dm_block_state after[] = { DM_BLOCK_GOOD, DM_BLOCK_SECOND_TRY };
    for (int i = 0; i < tries; i++)
        if (came(k, sector, count, status))
        {
            const bool fine = !(*status & DM_CHIP_ERRORS) || k->b->in_parts || each_alone(k, sector, count);
            return fine ? after[i] : DM_BLOCK_BAD;
        }
    return DM_BLOCK_BAD;
}

static void lose(dm_bad_block *x, dm_block_loss loss, bool photos)
{
    if (loss <= x->loss)
        return;
    x->loss = loss;
    x->photos = photos;
}

// What a part of a bad block is for. A cluster without a file in it is unused.
static place_kind use_of(job *k, const place *p)
{
    if (p->kind != PLACE_CLUSTER)
        return p->kind;
    const uint32_t next = dm_fat_follow(p->photos ? &k->n->photo : &k->n->main, p->cluster);
    if (next == DM_FAT_ERR)
        return PLACE_UNKNOWN;
    return next == 0 || next == DM_FAT_BAD ? PLACE_UNUSED : PLACE_CLUSTER;
}

// Whose cluster it is, is looked up later.
static void part_lost(job *k, dm_bad_block *x, const place *p, place_kind use)
{
    if (use == PLACE_START)
        lose(x, DM_LOST_START, false);
    else if (use == PLACE_TABLE)
        lose(x, DM_LOST_TABLE, p->photos);
    else if (use == PLACE_UNKNOWN || (use == PLACE_CLUSTER && k->nlost == LOST_MAX))
        lose(x, DM_LOST_UNKNOWN, p->photos);
    else if (use == PLACE_CLUSTER)
        k->lost[k->nlost++] = (lost_cluster){ x, p->cluster, p->photos, false };
}

static dm_bad_block *new_bad_block(dm_blocks *b, uint32_t block, uint32_t sector, uint32_t status)
{
    dm_bad_block *x = &b->list[b->bad++];
    x->block = block;
    x->sector = sector;
    x->status = status;
    return x;
}

// Reads a block in parts that belong to one cluster each. Its state is that of the worst part. Once a part failed
// twice, the block is bad. The other parts can only add to what is lost, so one try is enough for them, and those
// with nothing in them are left out.
static dm_block_state read_parts(job *k, uint32_t block, uint32_t first, uint32_t end)
{
    dm_block_state worst = DM_BLOCK_GOOD;
    dm_bad_block *x = NULL;
    for (uint32_t s = first, part_end; s < end; s = part_end)
    {
        const place p = place_of(k->n, s);
        part_end = DM_MIN(DM_MIN(p.end, s + PART), end);
        if (x && use_of(k, &p) == PLACE_UNUSED)
            continue;
        if (s > first && !go_on(k))
            return x ? DM_BLOCK_BAD : DM_BLOCK_UNREAD;
        uint32_t status;
        const dm_block_state st = read_part(k, s, part_end - s, x ? 1 : 2, &status);
        worst = DM_MAX(worst, st);
        if (st != DM_BLOCK_BAD)
            continue;
        if (!x)
            x = new_bad_block(k->b, block, s, status);
        part_lost(k, x, &p, use_of(k, &p));
    }
    return worst;
}

static dm_block_state read_block(job *k, uint32_t block)
{
    const uint32_t first = block * DM_BLOCK_SECTORS, end = DM_MIN(first + DM_BLOCK_SECTORS, k->sectors);
    if (k->b->in_parts)
        return read_parts(k, block, first, end);

    uint32_t status;
    const bool good = came(k, first, end - first, &status) && !(status & DM_CHIP_ERRORS);
    const dm_block_state st = good ? DM_BLOCK_GOOD : read_parts(k, block, first, end);
    const bool odd = !good && st == DM_BLOCK_GOOD;
    k->odd = odd ? k->odd + 1 : 0;
    return odd ? DM_BLOCK_SECOND_TRY : st;
}

static void note_time(job *k, uint32_t block)
{
    dm_blocks *b = k->b;
    b->timed++;
    b->us += k->took;
    if (k->took <= b->slowest_us)
        return;
    b->slowest = block;
    b->slowest_us = k->took;
}

static void read_all(job *k)
{
    dm_blocks *b = k->b;
    bool go = go_on(k);
    while (go && b->done < b->total)
    {
        k->took = 0;
        const dm_block_state st = read_block(k, b->done);
        if (st == DM_BLOCK_UNREAD)
            return;
        if (st == DM_BLOCK_GOOD)
            note_time(k, b->done);
        b->state[b->done++] = (uint8_t)st;
        b->second_try += st == DM_BLOCK_SECOND_TRY;
        if (k->odd == ODD)
        {
            // This console cannot read so much at once, or the chip's answers mean something else.
            b->in_parts = true;
            b->second_try -= ODD;
            memset(b->state + b->done - ODD, DM_BLOCK_GOOD, ODD);
            k->odd = 0;
        }
        const bool dead = b->bad == DEAD && b->done == DEAD;
        b->gave_up = b->done < b->total && (dead || b->bad == DM_BLOCKS_GIVE_UP);
        go = !b->stopped && go_on(k) && !b->gave_up;
    }
}

// ---------------------------------------------------------------------------
// which files the bad blocks hit

#define FOLDERS_MAX 4096 // on a damaged NAND, folders can lead round in circles

typedef struct
{
    uint32_t cluster; // where it starts, 0 = the top folder
    int parent;       // the folder it is in
    char name[24];
} folder;

typedef struct
{
    job *k;
    dm_fat *v;
    bool photos;
    bool partly;   // a folder could not be read, or there were too many
    bool no_table; // the file table could not be read, and trying takes long
    folder *list;
    int n, room;
    dm_fat_dir dir;
} search;

static bool is_dots(const dm_fat_dirent *e)
{
    return !strcmp(e->name, ".") || !strcmp(e->name, "..");
}

// The path of something in a folder, written from its end. When it gets too long, its start is left out.
static void path_of(const search *f, int parent, const char *name, char out[DM_LOST_NAME])
{
    const size_t dots = 3; // there is always room for these
    size_t at = DM_LOST_NAME - 1;
    out[at] = '\0';
    for (int i = -1; i != 0; i = i < 0 ? parent : f->list[i].parent) // the thing itself, then its folders. 0 = the top
    {
        if (i > 0)
            name = f->list[i].name;
        const size_t l = strlen(name);
        if (at < dots + l + 1)
        {
            at -= dots;
            memcpy(out + at, "...", dots);
            break;
        }
        at -= l;
        memcpy(out + at, name, l);
        out[--at] = '/';
    }
    memmove(out, out + at, DM_LOST_NAME - at);
}

static void is_hit(search *f, lost_cluster *l, int parent, const dm_fat_dirent *e)
{
    dm_bad_block *x = l->block;
    char path[DM_LOST_NAME], name[40];
    l->found = true;
    lose(x, DM_LOST_FILE, f->photos);
    dm_strlcpy(name, e->name, sizeof(name));
    path_of(f, parent, name, path);
    if (x->files && !strcmp(path, x->file))
        return; // another cluster of the same file
    if (!x->files++)
        dm_strlcpy(x->file, path, sizeof(x->file));
}

// Does a file or folder have clusters that could not be read?
static void look_at(search *f, int parent, const dm_fat_dirent *e)
{
    job *k = f->k;
    uint32_t c = e->cluster;
    for (uint32_t len = 0; dm_fat_clus_ok(f->v, c) && len < f->v->num_clusters; len++)
    {
        for (int i = 0; i < k->nlost; i++)
            if (k->lost[i].cluster == c && k->lost[i].photos == f->photos)
                is_hit(f, &k->lost[i], parent, e);
        c = dm_fat_follow(f->v, c);
    }
    f->no_table = c == DM_FAT_ERR;
}

static bool add_folder(search *f, uint32_t cluster, int parent, const char *name)
{
    if (f->n == f->room)
    {
        const int room = f->room ? f->room * 2 : 64;
        folder *more = f->n < FOLDERS_MAX ? realloc(f->list, (size_t)room * sizeof(*more)) : NULL;
        if (!more)
            return false;
        f->list = more;
        f->room = room;
    }
    folder *d = &f->list[f->n++];
    d->cluster = cluster;
    d->parent = parent;
    dm_strlcpy(d->name, name, sizeof(d->name));
    return true;
}

static void look_in_folder(search *f, int i)
{
    dm_fat_dirent e;
    int got = -1;
    if (dm_fat_opendir(f->v, f->list[i].cluster, &f->dir))
        while (!f->no_table && (got = dm_fat_readdir(&f->dir, &e)) == 1)
        {
            if (is_dots(&e) || !dm_fat_clus_ok(f->v, e.cluster))
                continue;
            look_at(f, i, &e);
            if ((e.attr & DM_ATTR_DIR) && !add_folder(f, e.cluster, i, e.name))
                f->partly = true;
        }
    if (got < 0 || f->no_table)
        f->partly = true;
}

static void find_files(job *k, bool photos)
{
    int wanted = 0;
    for (int i = 0; i < k->nlost; i++)
        wanted += k->lost[i].photos == photos;
    if (!wanted)
        return;
    search *f = calloc(1, sizeof(*f));
    if (f)
    {
        f->k = k;
        f->v = photos ? &k->n->photo : &k->n->main;
        f->photos = photos;
        f->partly = !add_folder(f, 0, 0, "");
        for (int i = 0; i < f->n && !f->no_table; i++)
            look_in_folder(f, i);
    }
    // What belongs to no file is not missed, but only when every folder was seen.
    if (!f || f->partly)
        for (int i = 0; i < k->nlost; i++)
            if (k->lost[i].photos == photos && !k->lost[i].found)
                lose(k->lost[i].block, DM_LOST_UNKNOWN, photos);
    if (f)
        free(f->list);
    free(f);
}

bool dm_blocks_read(dm_blocks *b, dm_nand *n, dm_chip_read_fn read, dm_progress_fn cb, void *ctx)
{
    memset(b, 0, sizeof(*b));
    job *k = calloc(1, sizeof(*k));
    uint8_t *buf = k ? aligned_alloc(32, DM_BLOCK_SECTORS * 512) : NULL;
    if (!buf)
    {
        free(k);
        b->no_memory = true;
        return false;
    }
    k->b = b;
    k->n = n;
    k->read = read;
    k->cb = cb;
    k->ctx = ctx;
    k->buf = buf;
    k->sectors = dm_nand_used(n->bd);
    b->total = DM_MIN((k->sectors + DM_BLOCK_SECTORS - 1) / DM_BLOCK_SECTORS, DM_BLOCKS_MAX);
    read_all(k);
    find_files(k, false);
    find_files(k, true);
    free(buf);
    free(k);
    return b->done > 0;
}

// ---------------------------------------------------------------------------
// the result

dm_block_loss dm_blocks_loss(const dm_blocks *b)
{
    dm_block_loss worst = DM_LOST_NOTHING;
    for (uint32_t i = 0; i < b->bad; i++)
        worst = DM_MAX(worst, b->list[i].loss);
    return worst;
}

dm_status dm_blocks_status(const dm_blocks *b)
{
    if (b->gave_up)
        return ST_FAIL;
    if (b->bad > DM_BLOCKS_FEW)
        return ST_WARN;
    return b->done < b->total ? ST_INFO : ST_PASS;
}

int dm_blocks_health(const dm_blocks *b)
{
    return b->done && b->done == b->total ? 100 - (int)b->bad : -1;
}

static void report_block(const dm_bad_block *x, dm_section *s)
{
    const unsigned long no = x->block;
    switch (x->loss)
    {
    case DM_LOST_START:
        sec_text(s, "Block %lu: the program that starts the DSi", no);
        break;
    case DM_LOST_TABLE:
        sec_text(s, x->photos ? "Block %lu: the file table of the photos" : "Block %lu: the file table of the system", no);
        break;
    case DM_LOST_FILE:
        if (x->files > 1)
            sec_text(s, "Block %lu: %-s and %lu more", no, x->file, (unsigned long)x->files - 1);
        else
            sec_text(s, "Block %lu: %-s", no, x->file);
        break;
    case DM_LOST_UNKNOWN:
        sec_text(s, "Block %lu: not known what is on it", no);
        break;
    default:
        sec_text(s, "Block %lu: nothing is stored on it", no);
        break;
    }
}

// How many there are, and what to make of that.
static void report_number(const dm_blocks *b, dm_section *s)
{
    const unsigned long bad = b->bad, done = b->done, total = b->total;
    if (done < total)
        sec_add(s, dm_blocks_status(b), LN_TEXT, "Bad blocks: %lu in the first %lu of %lu", bad, done, total);
    else
        sec_add(s, dm_blocks_status(b), LN_TEXT, "Bad blocks: %lu of %lu", bad, total);
    if (b->gave_up)
        sec_note(s, "DS Medic stopped there, because there may be many more. Make a NAND backup now, while the rest can "
                    "be read.");
    else if (b->bad > DM_BLOCKS_FEW)
        sec_note(s, "One or two are normal, more can mean that the chip is wearing out. Make a NAND backup, and check "
                    "again in a few weeks: the number should not grow.");
    else if (b->bad)
        sec_note(s, "That is normal: flash memory has a few bad blocks.");
    else if (done == total)
        sec_note(s, "Every block can be read. When one wears out, the chip puts a spare one in its place by itself. It "
                    "does not say how often that happened, so such blocks are not counted here.");
}

// What was stored on them. Which files a DSi needs is not known here: the check of the files says that.
static void report_loss(const dm_blocks *b, dm_section *s)
{
    switch (dm_blocks_loss(b))
    {
    case DM_LOST_START:
        sec_fail(s, "The program that starts the DSi is on a bad block");
        break;
    case DM_LOST_TABLE:
        sec_fail(s, "A file table is on a bad block");
        break;
    case DM_LOST_FILE:
        sec_warn(s, "A file is on a bad block");
        break;
    case DM_LOST_UNKNOWN:
        sec_warn(s, "Not known what is on a bad block");
        break;
    default:
        sec_note(s, "Nothing is stored there, so nothing is lost. When something is written there, the chip can use a "
                    "spare block.");
        return;
    }
    sec_note(s, "What was stored there cannot be read any more. Make a NAND backup now, while the rest can be read, "
                "and ask for help with this report before you change anything.");
}

void dm_blocks_report(const dm_blocks *b, dm_section *s)
{
    enum
    {
        SHOWN = 8 // so many bad blocks get a line
    };
    sec_head(s, "Bad blocks");
    if (!b || !b->done)
    {
        sec_skip(s, !b || b->no_memory ? "Not enough memory to look for bad blocks" : "Not checked for bad blocks");
        return;
    }
    report_number(b, s);
    if (dm_blocks_health(b) >= 0)
        sec_bar(s, ST_NONE, dm_blocks_health(b), "Block health: 1%% less for each bad block");
    if (b->bad)
        report_loss(b, s);
    for (uint32_t i = 0; i < b->bad && i < SHOWN; i++)
        report_block(&b->list[i], s);
    if (b->bad > SHOWN)
        sec_text(s, "and %lu more", (unsigned long)b->bad - SHOWN);
    if (b->second_try)
        sec_info(s, "%lu {1?block|blocks} could only be read the second time", (unsigned long)b->second_try);

    const unsigned long done = b->done;
    char size[16];
    dm_fmt_size(size, sizeof(size), (uint64_t)done * DM_BLOCK_SECTORS * 512);
    sec_kv(s, ST_NONE, "Read", b->in_parts ? "%s, %lu blocks of 128 KB, in parts" : "%s, %lu blocks of 128 KB", size, done);
    if (b->us)
    {
        const unsigned long each = (unsigned long)(b->us / b->timed);
        sec_kv(s, ST_NONE, "Speed", "%lu KB/s", (unsigned long)((uint64_t)b->timed * 128 * 1000000 / b->us));
        sec_kv(s, ST_NONE, "Slowest block", "%lu ms (no. %lu), on average %lu ms", (unsigned long)b->slowest_us / 1000,
               (unsigned long)b->slowest, each / 1000);
    }
    if (b->bad)
        sec_kv(s, ST_NONE, "Chip's answer", "%s",
               !b->list[0].status                       ? "none"
               : b->list[0].status & DM_CHIP_ECC_FAILED ? "its error correction failed"
                                                        : "it reports an error");
}
