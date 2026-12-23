// DS Medic - is a NAND backup complete, readable and from this console?
// SPDX-License-Identifier: MIT
#include "nandbackup.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>

#include "dsinand.h"
#include "fatfix.h"
#include "hash.h"
#include "lang.h"

#define BLOCK 64u         // sectors read at once (32 KB)
#define BOOT_END 0x274u   // sectors 1..BOOT_END-1: the boot loader, the same on a console all its life
#define P1_END (DM_DSI_P1_LBA + DM_DSI_P1_SIZE) // the end of the second partition: all that a DSi uses

typedef struct
{
    const dm_nb_in *in;
    uint32_t sectors;
    uint8_t *differs; // one bit for each block: the backup is not the same there as the NAND
    uint8_t *a, *b;   // BLOCK sectors each
} work;

static bool differs(const work *w, uint32_t block)
{
    return w->differs[block / 8] >> (block % 8) & 1;
}

static void xor_with(uint8_t *out, const uint8_t *in, uint32_t len)
{
    for (uint32_t i = 0; i < len; i++)
        out[i] ^= in[i];
}

// The backup, decrypted, as a device.
static bool decrypted_read(void *ctx, uint32_t sector, uint32_t count, void *buf)
{
    work *w = ctx;
    uint8_t *out = buf;
    while (count)
    {
        uint32_t n = DM_MIN(count, BLOCK - sector % BLOCK);
        if (sector + n > w->sectors || !dm_bd_read(w->in->plain, sector, n, out))
            return false;
        if (differs(w, sector / BLOCK))
        {
            // decrypted = NAND decrypted ^ NAND as it is ^ backup as it is
            if (!dm_bd_read(w->in->raw, sector, n, w->a) || !dm_bd_read(w->in->file, sector, n, w->b))
                return false;
            xor_with(out, w->a, n * 512);
            xor_with(out, w->b, n * 512);
        }
        out += n * 512;
        sector += n;
        count -= n;
    }
    return true;
}

static bool progress(const dm_nb_in *in, int pct, const char *what)
{
    return !in->cb || in->cb(in->ctx, pct, what);
}

// Three tries, as a card or the NAND may fail once.
static bool read_block(const dm_blockdev *bd, uint32_t sector, uint32_t n, uint8_t *buf)
{
    for (int i = 0; i < 3; i++)
        if (dm_bd_read(bd, sector, n, buf))
            return true;
    return false;
}

// ---------------------------------------------------------------------------
// the backup's own file system

static bool title_bad(const dm_title *t)
{
    return !t->tmd_ok || !t->content_present || !t->size_ok || (t->hash_checked && !t->hash_ok);
}

static bool title_bad_there(const dm_nand *n, const dm_title *t)
{
    for (int i = 0; n && i < n->ntitles; i++)
        if (n->titles[i].tid_high == t->tid_high && n->titles[i].tid_low == t->tid_low)
            return title_bad(&n->titles[i]);
    return false;
}

static bool file_bad(const dm_nand *n, int i)
{
    return n && i < n->nsys && n->sys[i].required && (!n->sys[i].present || n->sys[i].blank);
}

static uint32_t errors_in(const dm_nand *n)
{
    return n && n->main_chk_ran ? dm_chk_errors(&n->main_chk) : 0;
}

// Is the backup sound? What is just as damaged on the NAND now (nand, may be
// NULL) is not held against it: the console works with that.
static bool sound(const dm_nand *b, const dm_nand *nand, char *why, size_t wl)
{
    if (b->main_rc != DM_FAT_OK || b->photo_rc != DM_FAT_OK)
    {
        phrase(why, wl, "Its file system cannot be opened.");
        return false;
    }
    if (b->main_fatdiff > 0 && !(nand && nand->main_fatdiff > 0))
    {
        phrase(why, wl, "The two copies of its file table (FAT) differ.");
        return false;
    }
    if (errors_in(b) > errors_in(nand))
    {
        phrase(why, wl, "Its file system has errors.");
        return false;
    }
    for (int i = 0; i < b->nsys; i++)
        if (file_bad(b, i) && !file_bad(nand, i))
        {
            phrase(why, wl, "The system file %s in it is damaged.", b->sys[i].path);
            return false;
        }
    for (int i = 0; i < b->ntitles; i++)
        if (title_bad(&b->titles[i]) && !title_bad_there(nand, &b->titles[i]))
        {
            phrase(why, wl, "%s in it is damaged.", b->titles[i].name);
            return false;
        }
    return true;
}

typedef struct
{
    const dm_nb_in *in;
    int lo, hi;
} part;

static bool part_cb(void *ctx, int pct, const char *what)
{
    const part *p = ctx;
    return progress(p->in, p->lo + pct * (p->hi - p->lo) / 100, what);
}

static dm_nb_verdict look_inside(work *w, dm_nb_result *r)
{
    dm_blockdev dec = { decrypted_read, w, w->sectors, NULL };
    part p = { w->in, 85, 97 };
    const dm_nand_opts o = {
        .verify_hashes = true, .include_dsiware = true, .run_chkdsk = true, .compare_fats = true, .cb = part_cb, .ctx = &p,
    };
    dm_nand *b = malloc(sizeof(*b)), *nand = NULL;
    dm_nb_verdict v = DM_NB_STOPPED;
    if (!b || !dm_nand_analyze(b, &dec, NULL, &o))
        goto out;
    v = DM_NB_OLDER;
    if (!sound(b, NULL, r->why, sizeof(r->why)))
    {
        // is it the same on the NAND?
        p.lo = 97;
        p.hi = 100;
        v = DM_NB_STOPPED;
        nand = malloc(sizeof(*nand));
        if (!nand || !dm_nand_analyze(nand, w->in->plain, NULL, &o))
            goto out;
        if (sound(b, nand, r->why, sizeof(r->why)))
            r->why[0] = '\0';
        // With its SHA-1 right, the file is what the NAND was then: a fault that has been repaired since.
        v = !r->why[0] || (r->sha1_ok && b->main_rc == DM_FAT_OK) ? DM_NB_OLDER : DM_NB_DAMAGED;
    }
    for (int i = 0; i < b->ntitles; i++)
        r->titles += b->titles[i].hash_checked && b->titles[i].hash_ok;
out:
    free(b);
    free(nand);
    return v;
}

// ---------------------------------------------------------------------------

// The first sector is the NAND's own, or this console's keys turn it into a DSi's partition table.
static bool from_this_console(work *w)
{
    uint8_t s[512];
    dm_mbr m;
    if (!read_block(w->in->file, 0, 1, w->a) || !read_block(w->in->raw, 0, 1, w->b))
        return false;
    if (memcmp(w->a, w->b, 512) == 0)
        return true;
    w->differs[0] = 0xFF; // for decrypted_read(): take the backup's data, not the NAND's
    bool ok = decrypted_read(w, 0, 1, s) && dm_mbr_parse(s, &m) && m.p[0].lba == DM_DSI_P0_LBA &&
              m.p[0].sectors == DM_DSI_P0_SIZE && m.p[1].lba == DM_DSI_P1_LBA && m.p[1].sectors == DM_DSI_P1_SIZE;
    w->differs[0] = 0;
    return ok;
}

static dm_nb_verdict check(work *w, dm_nb_result *r)
{
    const dm_nb_in *in = w->in;
    const uint32_t nblocks = (w->sectors + BLOCK - 1) / BLOCK;
    if (!in->file->num_sectors)
        return DM_NB_CUT;
    if (!read_block(in->file, 0, 1, w->a))
        return DM_NB_UNREADABLE;
    if (!read_block(in->raw, 0, 1, w->a) || !read_block(in->plain, 0, 1, w->a))
        return DM_NB_NAND_ERROR;
    if (!from_this_console(w))
        return DM_NB_FOREIGN;
    if (in->file->num_sectors < P1_END)
        return DM_NB_CUT;

    // a shorter copy than the one that was made cannot have its SHA-1
    const uint8_t *sha1 = in->file->num_sectors == w->sectors ? in->sha1 : NULL;
    dm_sha1_ctx sh;
    dm_sha1_init(&sh);
    uint32_t changed = 0;
    bool boot_same = true;
    for (uint32_t i = 0; i < nblocks; i++)
    {
        uint32_t s = i * BLOCK, n = DM_MIN(BLOCK, w->sectors - s);
        r->bad_sector = s;
        if (!read_block(in->file, s, n, w->a))
            return DM_NB_UNREADABLE;
        if (!read_block(in->raw, s, n, w->b))
            return DM_NB_NAND_ERROR;
        if (sha1)
            dm_sha1_update(&sh, w->a, n * 512);
        if (memcmp(w->a, w->b, n * 512) != 0)
        {
            w->differs[i / 8] |= (uint8_t)(1u << (i % 8));
            // between the boot loader and the first partition, only leftovers of the factory differ
            changed += s + n > DM_DSI_P0_LBA && s < P1_END;
            uint32_t lo = DM_MAX(s, 1u), hi = DM_MIN(s + n, BOOT_END);
            if (lo < hi && memcmp(w->a + (lo - s) * 512, w->b + (lo - s) * 512, (hi - lo) * 512) != 0)
                boot_same = false;
        }
        if (!progress(in, (int)(i * 85 / nblocks), "Comparing the backup with the NAND"))
            return DM_NB_STOPPED;
    }
    r->bad_sector = 0;

    // the SHA-1 that was saved with it: of the NAND alone, or of the whole file
    bool sha1_wrong = false;
    if (sha1)
    {
        uint8_t h[20];
        dm_sha1_ctx whole = sh;
        dm_sha1_final(&sh, h);
        r->sha1_ok = memcmp(h, sha1, 20) == 0;
        if (!r->sha1_ok && in->tail)
        {
            dm_sha1_update(&whole, in->tail, in->tail_len);
            dm_sha1_final(&whole, h);
            r->sha1_ok = memcmp(h, sha1, 20) == 0;
        }
        sha1_wrong = !r->sha1_ok;
    }
    if (!boot_same)
    {
        phrase(r->why, sizeof(r->why), "Its boot loader is not the one on this console.");
        return DM_NB_DAMAGED;
    }
    if (!changed)
        return DM_NB_EXACT;
    if (sha1_wrong)
    {
        phrase(r->why, sizeof(r->why), "It is not the same any more as when it was made: its checksum (SHA-1) is wrong.");
        return DM_NB_DAMAGED;
    }
    r->changed_pct = DM_MAX(changed * 100 / nblocks, 1u);
    return look_inside(w, r);
}

dm_nb_verdict dm_nand_backup_check(const dm_nb_in *in, dm_nb_result *r)
{
    memset(r, 0, sizeof(*r));
    r->sectors = dm_nand_used(in->plain);
    // a backup may leave out what comes after the second partition: no DSi uses it
    work w = { in, DM_MIN(r->sectors, DM_MAX(in->file->num_sectors, P1_END)), NULL, NULL, NULL };
    w.differs = calloc(1, w.sectors / BLOCK / 8 + 1);
    w.a = aligned_alloc(32, BLOCK * 512); // the console reads faster into aligned memory
    w.b = aligned_alloc(32, BLOCK * 512);
    r->verdict = w.differs && w.a && w.b ? check(&w, r) : DM_NB_STOPPED;
    free(w.differs);
    free(w.a);
    free(w.b);
    if (r->verdict != DM_NB_DAMAGED && r->verdict != DM_NB_OLDER)
        r->why[0] = '\0';
    return r->verdict;
}

bool dm_sha1_text(const char *text, uint8_t out[20])
{
    for (int i = 0; i < 40; i++)
    {
        int c = tolower((unsigned char)text[i]);
        int v = c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1;
        if (v < 0) // also the end of the text
            return false;
        out[i / 2] = (uint8_t)(i % 2 ? out[i / 2] | v : v << 4);
    }
    return true;
}

// ---------------------------------------------------------------------------
// where backups are

// nand.bin, DSi-1.mmc, nand_backup_2.bin: a file that is meant to be a NAND backup, whatever its size
static bool named_like_one(const char *name)
{
    char low[64];
    size_t n = 0;
    for (; name[n] && n < sizeof(low) - 1; n++)
        low[n] = (char)tolower((unsigned char)name[n]);
    low[n] = '\0';
    const char *ext = strrchr(low, '.');
    return ext && (!strcmp(ext, ".bin") || !strcmp(ext, ".img") || !strcmp(ext, ".mmc")) &&
           (strstr(low, "nand") || !strncmp(low, "dsi-", 4));
}

static void add(dm_nb_file *out, int max, int *n, const char *dir, const char *name, uint32_t size)
{
    bool right_size = size >= DM_NB_FILE_MIN && size <= DM_NB_FILE_MAX;
    if (*n >= max || (!right_size && !(named_like_one(name) && size >= 1u << 20)))
        return;
    int len = snprintf(out[*n].path, sizeof(out[0].path), "%s/%s", dir, name);
    if (len < 0 || (size_t)len >= sizeof(out[0].path))
        return;
    out[(*n)++].size = size;
}

static bool goes_before(const dm_nb_file *a, const dm_nb_file *b)
{
    bool as = a->size >= DM_NB_FILE_MIN, bs = b->size >= DM_NB_FILE_MIN;
    return as != bs ? as : strcasecmp(a->path, b->path) < 0;
}

int dm_nand_backup_files(const dm_vfs *fs, dm_nb_file *out, int max)
{
    int n = 0;
    if (!fs->list)
        return 0;
    char name[64];
    uint32_t size;
    bool dir;
    char dirs[24][64]; // folders of the root that may have a nand.bin of their own
    int ndirs = 0;
    for (int i = 0; i < 2000 && fs->list(fs->ctx, "/", i, name, sizeof(name), &size, &dir); i++)
    {
        if (!dir)
            add(out, max, &n, "", name, size);
        else if (ndirs < (int)DM_ARRAY_LEN(dirs) && name[0] != '_' && name[0] != '.' && strcasecmp(name, "DSMedic") != 0)
            dm_strlcpy(dirs[ndirs++], name, sizeof(dirs[0]));
    }
    for (int i = 0; i < 500 && fs->list(fs->ctx, "/DSMedic", i, name, sizeof(name), &size, &dir); i++)
        if (!dir)
            add(out, max, &n, "/DSMedic", name, size);
    for (int i = 0; i < ndirs; i++)
    {
        char d[72], p[96];
        snprintf(d, sizeof(d), "/%s", dirs[i]);
        snprintf(p, sizeof(p), "%s/nand.bin", d);
        if (fs->stat(fs->ctx, p, &size, &dir) && !dir)
            add(out, max, &n, d, "nand.bin", size);
    }
    // those of the right size first, then by name
    for (int i = 1; i < n; i++)
        for (int j = i; j > 0 && goes_before(&out[j], &out[j - 1]); j--)
        {
            dm_nb_file t = out[j];
            out[j] = out[j - 1];
            out[j - 1] = t;
        }
    return n;
}
