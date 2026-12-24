// DS Medic - NAND backups: finds, checks and makes them.
//
// Nothing here writes to the NAND. A backup is a copy of the chip as it is,
// encrypted with the console's own keys, and then 64 bytes that other tools
// need to decrypt it on a PC. The check itself is in src/core/nand/nandbackup.c.
//
// A backup that was checked once counts for as long as DS Medic runs, so
// nobody has to wait for the same check twice.
// SPDX-License-Identifier: MIT
#include "repairmode.h"
#include "hash.h"
#include "lang.h"
#include "nandbackup.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#define FILES_MAX 8
#define CHUNK 64 // sectors read and written at once (32 KB)

static dm_nb_file g_good; // the backup that was checked; path "" = none yet

static const char *name_of(const char *path)
{
    const char *s = strrchr(path, '/');
    return s ? s + 1 : path;
}

// For the screen. Other tools name the backup's folder after the console's
// NAND chip (DT and 16 digits): that is left out, as people share pictures.
static const char *shown(const char *path)
{
    return strncmp(path, "/DT", 3) ? path : name_of(path);
}

static void on_card(const char *path, char *out, size_t len)
{
    size_t bl = strlen(plat_root());
    snprintf(out, len, "%.*s%s", (int)(bl && plat_root()[bl - 1] == '/' ? bl - 1 : bl), plat_root(), path);
}

static int find(dm_nb_file files[FILES_MAX])
{
    const dm_vfs *fs = card_files();
    int n = fs ? dm_nand_backup_files(fs, files, FILES_MAX) : 0;
    card_files_close();
    return n;
}

const char *nand_backup_checked(void)
{
    uint32_t size;
    bool dir;
    const dm_vfs *fs = card_files();
    if (!g_good.path[0] || !fs || !fs->stat(fs->ctx, g_good.path, &size, &dir) || dir || size != g_good.size)
        return NULL;
    return name_of(g_good.path);
}

// ---------------------------------------------------------------------------
// checking

typedef struct
{
    FILE *f;
    uint32_t at; // where the next read goes on without seeking
} backup_file;

static bool file_read(void *ctx, uint32_t sector, uint32_t count, void *buf)
{
    backup_file *b = ctx;
    if (sector != b->at && fseek(b->f, (long)sector * 512, SEEK_SET) != 0)
        return false;
    bool ok = fread(buf, 512, count, b->f) == count;
    b->at = ok ? sector + count : 0xFFFFFFFFu;
    return ok;
}

static bool raw_read(void *ctx, uint32_t sector, uint32_t count, void *buf)
{
    (void)ctx;
    return plat_nand_raw_read(sector, count, buf);
}

// The SHA-1 that was saved with the backup: nand.bin.sha1 next to nand.bin.
static bool saved_sha1(const char *path, uint8_t out[20])
{
    char p[DM_PATH_MAX], text[64] = "";
    snprintf(p, sizeof(p), "%.200s.sha1", path);
    const dm_vfs *fs = card_files();
    return fs && fs->read(fs->ctx, p, 0, text, sizeof(text) - 1) >= 40 && dm_sha1_text(text, out);
}

static void check(const dm_nb_file *file, dm_nb_result *r)
{
    memset(r, 0, sizeof(*r));
    r->verdict = DM_NB_UNREADABLE;
    char p[DM_PATH_MAX];
    on_card(file->path, p, sizeof(p));
    backup_file b = { fopen(p, "rb"), 0 };
    if (!b.f)
        return;
    setvbuf(b.f, NULL, _IONBF, 0);
    uint8_t tail[512], sha1[20];
    const uint32_t whole = file->size / 512, rest = file->size % 512;
    const dm_blockdev dev = { file_read, &b, whole, NULL }, raw = { raw_read, NULL, 0, NULL };
    dm_nb_in in = { .file = &dev, .raw = &raw, .plain = plat_bd_nand(), .cb = work_progress_cb };
    if (rest && fseek(b.f, (long)whole * 512, SEEK_SET) == 0 && fread(tail, 1, rest, b.f) == rest)
    {
        in.tail = tail;
        in.tail_len = rest;
    }
    b.at = 0xFFFFFFFFu;
    if (saved_sha1(file->path, sha1))
        in.sha1 = sha1;
    dm_nand_backup_check(&in, r);
    fclose(b.f);
    memset(tail, 0, sizeof(tail)); // it holds the console ID
}

// What the check found, in a sentence or two.
static void words(const dm_nb_file *file, const dm_nb_result *r, char *out, size_t len)
{
    char have[16], need[16];
    dm_fmt_size(have, sizeof(have), file->size);
    dm_fmt_size(need, sizeof(need), (uint64_t)r->sectors * 512);
    switch (r->verdict)
    {
    case DM_NB_EXACT:
        dm_strlcpy(out, "It is an exact copy of this console's NAND as it is now.", len);
        break;
    case DM_NB_OLDER:
        if (r->why[0])
        {
            phrase(out, len, "It is from this console and exactly as it was made. The NAND had a fault then: %s", r->why);
            break;
        }
        phrase(out, len,
               "It is from this console, complete and undamaged. About %lu%% of the NAND has changed since it was made, "
               "which is normal.",
               (unsigned long)r->changed_pct);
        break;
    case DM_NB_CUT:
        phrase(out, len, "It is not complete: it has %s of %s.", have, need);
        break;
    case DM_NB_FOREIGN:
        dm_strlcpy(out, "It is not from this console, or not a NAND backup.", len);
        break;
    case DM_NB_UNREADABLE:
        phrase(out, len, "The card could not read it (sector %lu). The card may be failing.", (unsigned long)r->bad_sector);
        break;
    case DM_NB_DAMAGED:
        phrase(out, len, "It is damaged. %s", r->why);
        break;
    case DM_NB_NAND_ERROR:
        phrase(out, len, "The NAND could not be read (sector %lu), so nothing can be compared with it.",
               (unsigned long)r->bad_sector);
        break;
    default:
        dm_strlcpy(out, "The check was stopped.", len);
        break;
    }
}

// Checks files until one is good. The words are about the first one. -1: stopped by the user.
static int first_good(const dm_nb_file *files, int n, char *why, size_t wl)
{
    int good = 0;
    plat_sleep_allowed(false);
    work_begin("NAND backup", "Checking your NAND backup...");
    for (int i = 0; i < n && !good; i++)
    {
        dm_nb_result r;
        check(&files[i], &r);
        if (i == 0)
            words(&files[i], &r, why, wl);
        if (r.verdict == DM_NB_STOPPED)
            good = -1;
        else if (dm_nand_backup_good(r.verdict))
        {
            g_good = files[i];
            good = 1;
        }
    }
    work_end();
    plat_sleep_allowed(true);
    return good;
}

bool nand_backup_need(void)
{
    if (nand_backup_checked())
        return true;
    dm_nb_file files[FILES_MAX];
    int n = find(files);
    char why[300], t[600];
    if (n)
    {
        int good = first_good(files, n, why, sizeof(why));
        if (good > 0)
            return true;
        if (good < 0)
        {
            msg_box("Cancelled", "Nothing was changed.");
            return false;
        }
        phrase(t, sizeof(t), "%-s cannot be used:\n%s\n\nMake a new NAND backup now? It takes a few minutes.",
               name_of(files[0].path), why);
    }
    else
        phrase(t, sizeof(t),
               "Before anything writes to the NAND, there has to be a NAND backup of this console on the card. None was "
               "found.\n\nMake one now? It takes a few minutes.");
    return ask_yes_no("NAND backup needed", t, "Make backup", "Cancel") && nand_backup_make();
}

void nand_backup_check(void)
{
    dm_nb_file files[FILES_MAX];
    int n = find(files), sel = 0;
    if (!n)
    {
        msg_box("Check a NAND backup",
                "No NAND backup was found on the card.\n\nDS Medic looks in the root folder, in DSMedic, and for nand.bin "
                "in a folder of its own, where other tools put it.");
        return;
    }
    if (n > 1)
    {
        char about[FILES_MAX][160];
        menu_item items[FILES_MAX];
        for (int i = 0; i < n; i++)
        {
            char s[16];
            dm_fmt_size(s, sizeof(s), files[i].size);
            snprintf(about[i], sizeof(about[i]), "%.100s\n%s", shown(files[i].path), s);
            items[i] = (menu_item){ name_of(files[i].path), about[i], -1, false, NULL };
        }
        sel = menu_pick("Which backup?", items, n, &sel, NULL);
        if (sel < 0)
            return;
    }
    dm_nb_result r;
    plat_sleep_allowed(false);
    work_begin("Check a NAND backup", "Comparing the backup with the NAND");
    check(&files[sel], &r);
    work_end();
    plat_sleep_allowed(true);
    if (r.verdict == DM_NB_STOPPED)
        return;
    char why[300], t[500];
    words(&files[sel], &r, why, sizeof(why));
    bool good = dm_nand_backup_good(r.verdict);
    phrase(t, sizeof(t), "%-s\n\n%s\n\n%s", shown(files[sel].path), why,
           good ? "Keep a copy of it on a PC. Do not share it: it belongs to this console only."
                : "Make a new one with \"Make a NAND backup\", and keep it on a PC.");
    if (good)
        g_good = files[sel];
    repair_log(good ? ST_PASS : ST_WARN, "NAND backup %-s checked: %s", name_of(files[sel].path), why);
    result_box(good ? ST_PASS : ST_WARN, good ? "Good backup" : "Not a good backup", t);
}

// ---------------------------------------------------------------------------
// making one

typedef struct
{
    uint32_t sectors;
    uint8_t *buf;
    uint8_t foot[64];
    bool have_foot, cancelled;
    char err[120];
} new_backup;

static bool copy_nand(new_backup *b, const char *path, uint8_t sha1[20])
{
    FILE *f = fopen(path, "wb");
    if (!f)
    {
        dm_strlcpy(b->err, "The backup file could not be created on the card.", sizeof(b->err));
        return false;
    }
    setvbuf(f, NULL, _IONBF, 0);
    static const char k_card[] = "Writing the backup to the card failed (card full or failing?).";
    dm_sha1_ctx sh;
    dm_sha1_init(&sh);
    bool ok = true;
    for (uint32_t s = 0; ok && s < b->sectors; s += CHUNK)
    {
        uint32_t n = DM_MIN((uint32_t)CHUNK, b->sectors - s);
        bool rd = false;
        for (int a = 0; a < 3 && !rd; a++)
            rd = plat_nand_raw_read(s, n, b->buf);
        dm_sha1_update(&sh, b->buf, n * 512);
        if (!rd)
            phrase(b->err, sizeof(b->err), "The NAND could not be read at sector %lu. The NAND chip may be failing.",
                   (unsigned long)s);
        else if (fwrite(b->buf, 512, n, f) != n)
            dm_strlcpy(b->err, k_card, sizeof(b->err));
        else if (!work_tick((int)((uint64_t)s * 65 / b->sectors), NULL))
            b->cancelled = true;
        ok = !b->err[0] && !b->cancelled;
    }
    dm_sha1_final(&sh, sha1);
    // the eMMC CID and the console ID, which other tools need to decrypt the backup
    b->have_foot = ok && plat_nand_footer(b->foot);
    bool written = !b->have_foot || fwrite(b->foot, 1, sizeof(b->foot), f) == sizeof(b->foot);
    if ((fclose(f) != 0 || !written) && ok)
    {
        dm_strlcpy(b->err, k_card, sizeof(b->err));
        ok = false;
    }
    return ok;
}

static bool read_back(new_backup *b, const char *path, const uint8_t want[20])
{
    work_tick(65, "Reading the backup back to check it...");
    FILE *f = fopen(path, "rb");
    dm_sha1_ctx sh;
    dm_sha1_init(&sh);
    bool ok = f != NULL;
    if (f)
        setvbuf(f, NULL, _IONBF, 0);
    for (uint32_t s = 0; ok && s < b->sectors; s += CHUNK)
    {
        uint32_t n = DM_MIN((uint32_t)CHUNK, b->sectors - s);
        ok = fread(b->buf, 512, n, f) == n;
        dm_sha1_update(&sh, b->buf, n * 512);
        b->cancelled = !work_tick(65 + (int)((uint64_t)s * 35 / b->sectors), NULL);
        ok = ok && !b->cancelled;
    }
    if (ok && b->have_foot)
        ok = fread(b->buf, 1, sizeof(b->foot), f) == sizeof(b->foot) && memcmp(b->buf, b->foot, sizeof(b->foot)) == 0;
    if (f)
        fclose(f);
    uint8_t got[20];
    dm_sha1_final(&sh, got);
    if (ok && memcmp(want, got, 20) == 0)
        return true;
    if (!b->cancelled)
        dm_strlcpy(b->err, "The backup file did not read back correctly. The card may be failing.", sizeof(b->err));
    return false;
}

// nand_backup.bin.sha1, as Safe NAND Manager and dumpTool write it. A backup is as good without it.
static void save_sha1(const char *path, const uint8_t sha1[20])
{
    char p[DM_PATH_MAX + 8];
    snprintf(p, sizeof(p), "%s.sha1", path);
    FILE *f = fopen(p, "wb");
    if (!f)
        return;
    for (int i = 0; i < 20; i++)
        fprintf(f, "%02X", sha1[i]);
    fprintf(f, " *%s\n", name_of(path));
    bool ok = !ferror(f);
    if (fclose(f) != 0 || !ok)
        remove(p); // cut off: the card is full
}

// A name that is still free: DSMedic/nand_backup.bin, DSMedic/nand_backup_2.bin...
static bool free_name(dm_nb_file *out)
{
    const dm_vfs *fs = card_files();
    char dir[DM_PATH_MAX];
    if (!fs || !repair_path("", dir, sizeof(dir)))
        return false;
    uint32_t size;
    bool is_dir;
    for (int i = 1; i < 100; i++)
    {
        snprintf(out->path, sizeof(out->path), i == 1 ? "/DSMedic/nand_backup.bin" : "/DSMedic/nand_backup_%d.bin", i);
        if (!fs->stat(fs->ctx, out->path, &size, &is_dir))
            return true;
    }
    return false;
}

static bool room_for(uint32_t sectors)
{
    uint64_t need = (uint64_t)sectors * 512 + (4u << 20), have = 0;
    if (plat_card_free(&have) && have >= need)
        return true;
    char t[300], a[16], b[16];
    dm_fmt_size(a, sizeof(a), need);
    dm_fmt_size(b, sizeof(b), have);
    phrase(t, sizeof(t),
           "A NAND backup needs %s free on the card, but only %s is free.\n\nFree up some space, or copy a NAND backup of "
           "this console that you already have to the card's root folder, then try again.",
           a, b);
    msg_box("Not enough space", t);
    return false;
}

bool nand_backup_make(void)
{
    const dm_blockdev *nand = nand_here() ? plat_bd_nand() : NULL;
    if (!nand || !plat_root()[0])
    {
        msg_box("NAND backup", "The NAND cannot be read here (DSi mode is needed).");
        return false;
    }
    if (!fix_power_ok())
        return false;
    new_backup b;
    memset(&b, 0, sizeof(b));
    b.sectors = dm_nand_used(nand);
    if (!room_for(b.sectors))
        return false;
    dm_nb_file file;
    char path[DM_PATH_MAX], t[400];
    b.buf = aligned_alloc(32, CHUNK * 512);
    if (!b.buf || !free_name(&file))
    {
        free(b.buf);
        msg_box("NAND backup failed", "The backup file could not be created on the card. Nothing was changed.");
        return false;
    }
    on_card(file.path, path, sizeof(path));
    uint8_t sha1[20];
    plat_sleep_allowed(false);
    work_begin("NAND backup", "Copying the whole NAND to the card (it is only read)...");
    bool ok = copy_nand(&b, path, sha1) && read_back(&b, path, sha1);
    work_end();
    plat_sleep_allowed(true);
    // They hold the console ID: do not keep it in memory.
    memset(b.foot, 0, sizeof(b.foot));
    memset(b.buf, 0, CHUNK * 512);
    free(b.buf);
    if (!ok)
    {
        remove(path);
        if (b.cancelled)
        {
            repair_log(ST_WARN, "NAND backup cancelled");
            msg_box("NAND backup cancelled", "The unfinished backup file was deleted. Nothing was changed.");
            return false;
        }
        repair_log(ST_WARN, "NAND backup failed: %s", b.err);
        phrase(t, sizeof(t), "%s\n\nThe unfinished file was deleted. Nothing was changed.", b.err);
        msg_box("NAND backup failed", t);
        return false;
    }
    save_sha1(path, sha1);
    file.size = b.sectors * 512 + (b.have_foot ? (uint32_t)sizeof(b.foot) : 0);
    g_good = file;
    repair_log(ST_PASS, "NAND backup saved and verified (%lu MB%s)", (unsigned long)(b.sectors / 2048),
               b.have_foot ? ", with no$gba footer" : "");
    phrase(t, sizeof(t),
           "Saved and read back:\n%-s\n\nCopy it to a PC and keep it safe. It belongs to this console only, so do not share "
           "it.%s",
           file.path, b.have_foot ? "" : "\nNo console ID footer could be added.");
    msg_box("NAND backup saved", t);
    return true;
}

void nand_backup_tool(void)
{
    dm_nb_file files[FILES_MAX];
    char t[400];
    int n = find(files);
    while (n && files[n - 1].size < DM_NB_FILE_MIN) // cut off
        n--;
    if (n)
        phrase(t, sizeof(t), "There is a NAND backup on the card already:\n%-s\n\nMake another one?",
               shown(files[0].path));
    else
        phrase(t, sizeof(t),
               "Copies the NAND to the card and reads the copy back to check it. The NAND is only read.\n\nIt takes a few "
               "minutes and about 240 MB on the card.");
    if (ask_yes_no("Make a NAND backup", t, n ? "Make another" : "Start", "Back"))
        nand_backup_make();
}
