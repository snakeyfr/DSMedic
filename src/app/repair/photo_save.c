// DS Medic - copies the photos of the DSi's internal memory to the card.
//
// For a DSi whose NAND is failing, or before anything is changed there. The
// NAND is only read. On the card nothing is replaced: a photo that is there
// already is skipped, and another file with the same name is kept. Each copy
// is compared with the NAND afterwards.
// SPDX-License-Identifier: MIT
#include "repairmode.h"
#include "lang.h"
#include "photos.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#define PIECE 32768u    // bytes copied at once
#define FOLDER "Photos" // in DSMedic

typedef struct
{
    dm_fat *nand;
    uint8_t *a, *b; // PIECE bytes each
    int count;
    uint32_t bytes, done; // of all photos
    int n;                // which one it is now
    int saved, there, damaged, gone;
    bool stopped, card_failed;
} job;

static bool count_one(void *ctx, const char *folder, const dm_fat_dirent *photo)
{
    (void)folder;
    job *j = ctx;
    j->count++;
    j->bytes += photo->size;
    return true;
}

static bool tick(job *j, uint32_t at)
{
    char what[60];
    phrase(what, sizeof(what), "Photo %d of %d", j->n, j->count);
    int pct = j->bytes ? (int)((uint64_t)(j->done + at) * 100 / j->bytes) : 0;
    j->stopped = j->stopped || !work_tick(DM_MIN(pct, 100), what);
    return !j->stopped;
}

// Is path a copy of the photo? What cannot be read of it on the NAND any more cannot be compared: *whole tells
// whether the copy has all of the photo.
static bool same(job *j, const dm_fat_dirent *photo, const char *path, bool *whole)
{
    FILE *f = fopen(path, "rb");
    if (!f)
        return false;
    dm_fat_file from;
    dm_fat_fopen(j->nand, photo, &from);
    bool ok = true;
    int32_t n;
    uint32_t readable = 0;
    while (ok && (n = dm_fat_fread(&from, j->a, PIECE)) > 0)
    {
        ok = fread(j->b, 1, (size_t)n, f) == (size_t)n && memcmp(j->a, j->b, (size_t)n) == 0;
        readable += (uint32_t)n;
    }
    long size = fseek(f, 0, SEEK_END) == 0 ? ftell(f) : -1;
    fclose(f);
    *whole = size == (long)photo->size;
    return ok && (*whole || (readable && size == (long)readable));
}

// Writes what can be read of it.
static bool copy(job *j, const dm_fat_dirent *photo, const char *path, uint32_t *copied)
{
    FILE *f = fopen(path, "wb");
    if (!f)
        return false;
    dm_fat_file from;
    dm_fat_fopen(j->nand, photo, &from);
    bool ok = true;
    int32_t n;
    while (ok && (n = dm_fat_fread(&from, j->a, PIECE)) > 0)
    {
        ok = fwrite(j->a, 1, (size_t)n, f) == (size_t)n && tick(j, *copied / 2);
        *copied += (uint32_t)n;
    }
    return (fclose(f) == 0) && ok;
}

static bool save_one(void *ctx, const char *folder, const dm_fat_dirent *photo)
{
    job *j = ctx;
    j->n++;
    if (!tick(j, 0))
        return false;
    char dir[DM_PATH_MAX], path[DM_PATH_MAX + 48], name[40];
    snprintf(name, sizeof(name), FOLDER "/%.20s", folder);
    if (!repair_path(name, dir, sizeof(dir)))
    {
        j->card_failed = true;
        return false;
    }
    mkdir(dir, 0777);
    bool whole = false;
    for (int again = 0; again < 100; again++)
    {
        dm_photo_name(name, sizeof(name), photo->name, j->n, again ? again + 1 : 0);
        snprintf(path, sizeof(path), "%s/%s", dir, name);
        struct stat st;
        if (stat(path, &st) == 0)
        {
            if (!same(j, photo, path, &whole))
                continue; // another file: keep it, and look for the next name
            j->there++;
            break;
        }
        uint32_t copied = 0;
        bool written = copy(j, photo, path, &copied);
        if (written && copied && same(j, photo, path, &whole))
        {
            j->saved++;
            break;
        }
        remove(path);
        if (!written || copied)
        {
            j->card_failed = !j->stopped;
            return false;
        }
        whole = true;
        j->gone++; // nothing of the photo can be read
        break;
    }
    j->damaged += !whole;
    j->done += photo->size;
    return tick(j, 0);
}

static void tell(const job *j)
{
    char t[500] = "";
    const int got = j->saved + j->there;
    if (j->stopped)
        phrase(t, sizeof(t), "Stopped. %d of %d {2?photo|photos} {1?is|are} in DSMedic/" FOLDER " on the card.", got,
               j->count);
    else if (j->card_failed)
        phrase(t, sizeof(t),
               "Writing to the card failed. Is it full or failing?\n\n%d of %d {2?photo|photos} {1?is|are} in "
               "DSMedic/" FOLDER ".",
               got, j->count);
    else
    {
        if (got)
            phrase(t, sizeof(t), "%d {1?photo is|photos are} in DSMedic/" FOLDER " on the card, and checked.", got);
        if (j->there)
            phrase_add(t, sizeof(t), " %d {1?was|were} there already.", j->there);
        if (j->damaged)
            phrase_add(t, sizeof(t),
                       "\n\n%d {1?photo is|photos are} damaged on the DSi. DS Medic saved the part that can still be read.",
                       j->damaged);
        if (j->gone)
            phrase_add(t, sizeof(t), "%s%d {2?photo|photos} cannot be read any more.", got ? "\n\n" : "", j->gone);
    }
    phrase_add(t, sizeof(t), "\n\nThe photos on the DSi stay as they were.");
    const bool fine = !j->stopped && !j->card_failed && !j->damaged && !j->gone;
    repair_log(fine ? ST_PASS : ST_WARN,
               "Photos: %d saved to DSMedic/" FOLDER ", %d there already, %d damaged, %d unreadable, of %d%s", j->saved,
               j->there, j->damaged, j->gone, j->count, j->card_failed ? " (the card failed)" : j->stopped ? " (stopped)" : "");
    result_box(j->card_failed ? ST_FAIL : fine ? ST_PASS : ST_WARN,
               !got ? "No photo saved" : j->card_failed || j->stopped ? "Not all photos saved" : "Photos saved", t);
}

static bool room_for(const job *j)
{
    uint64_t have = 0, need = (uint64_t)j->bytes + (uint64_t)j->count * 32768u + (1u << 20);
    if (!plat_card_free(&have) || have >= need)
        return true;
    char t[200], a[16], b[16];
    dm_fmt_size(a, sizeof(a), need);
    dm_fmt_size(b, sizeof(b), have);
    phrase(t, sizeof(t), "The photos need %s free on the card, but only %s is free.", a, b);
    msg_box("Not enough space", t);
    return false;
}

void photos_save(void)
{
    static const char k_title[] = "Save your photos";
    const dm_blockdev *nand = nand_here() ? plat_bd_nand() : NULL;
    job j = { 0 };
    char folder[DM_PATH_MAX], t[300], size[16];
    j.nand = malloc(sizeof(*j.nand));
    j.a = aligned_alloc(32, PIECE);
    j.b = aligned_alloc(32, PIECE);
    int found = -1;
    if (nand && j.nand && j.a && j.b && dm_photos_mount(j.nand, nand) == DM_FAT_OK)
        found = dm_photos_each(j.nand, count_one, &j);
    if (!j.nand || !j.a || !j.b)
        msg_box(k_title, "Not enough memory.");
    else if (found < 0)
        msg_box(k_title, "The part of the internal memory with the photos cannot be read.\n\nThe details are in the "
                         "NAND check. A NAND backup made earlier may still have the photos.");
    else if (!found)
        msg_box(k_title, "There are no photos in the DSi's internal memory.");
    else if (!repair_path(FOLDER, folder, sizeof(folder)))
        msg_box(k_title, "The card cannot be written to.");
    else if (room_for(&j))
    {
        dm_fmt_size(size, sizeof(size), j.bytes);
        phrase(t, sizeof(t),
               "There {1?is|are} %d {1?photo|photos} (%s) in the DSi's internal memory.\n\nDS Medic copies {1?it|them} to "
               "DSMedic/" FOLDER " on the card. Nothing on the DSi is changed, and no file on the card is replaced.",
               j.count, size);
        if (ask_yes_no(k_title, t, "Save", "Cancel"))
        {
            mkdir(folder, 0777);
            plat_sleep_allowed(false);
            work_begin(k_title, "Copying...");
            dm_photos_each(j.nand, save_one, &j);
            work_end();
            plat_sleep_allowed(true);
            tell(&j);
        }
    }
    free(j.nand);
    free(j.a);
    free(j.b);
}
