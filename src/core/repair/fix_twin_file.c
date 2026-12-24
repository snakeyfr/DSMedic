// DS Medic - repairs a file that exists twice, like the DSi's settings: the
// good one is copied over the bad or missing one.
// SPDX-License-Identifier: MIT
#include "fatfix_parts.h"

#include <ctype.h>
#include <stdlib.h>
#include <string.h>

static bool chain_len(dm_fat *v, uint32_t c, uint32_t want, uint32_t *list)
{
    for (uint32_t i = 0; i < want; i++)
    {
        if (!dm_fat_clus_ok(v, c))
            return false;
        if (list)
            list[i] = c;
        uint32_t n = dm_fat_next(v, c, 0);
        if (i + 1 == want)
            return dm_fat_is_eoc(n);
        c = n;
    }
    return false;
}

// "TWLCFG1.dat" -> "TWLCFG1 DAT"
static bool make_83(const char *name, char out[11])
{
    memset(out, ' ', 11);
    const char *dot = strrchr(name, '.');
    size_t base = dot ? (size_t)(dot - name) : strlen(name);
    size_t ext = dot ? strlen(dot + 1) : 0;
    if (base == 0 || base > 8 || ext > 3)
        return false;
    for (size_t i = 0; i < base + (dot ? 1 + ext : 0); i++)
    {
        if (dot && name + i == dot)
            continue;
        unsigned char ch = (unsigned char)name[i];
        if (ch <= 0x20 || ch >= 0x7F || strchr("\"*+,/:;<=>?[\\]|.", ch))
            return false;
        ch = (unsigned char)toupper(ch);
        if (name + i < (dot ? dot : name + base))
            out[i] = (char)ch;
        else
            out[8 + (name + i - dot - 1)] = (char)ch;
    }
    return true;
}

static bool data_blank(const uint8_t *d, uint32_t n)
{
    bool z = true, ff = true;
    for (uint32_t i = 0; i < n; i++)
    {
        z &= d[i] == 0;
        ff &= d[i] == 0xFF;
    }
    return z || ff;
}

// Looks for a free entry in one sector of a folder: 1 = found, 0 = go on, -1 = there is none. Behind the end of a
// folder all has to be empty: when an entry takes the place of the end mark, what comes after it is in the folder too.
static int free_entry(const uint8_t sec[512], uint32_t *off)
{
    for (uint32_t o = 0; o < 512; o += 32)
        if (sec[o] == 0x00 || sec[o] == 0xE5)
        {
            *off = o;
            return sec[o] == 0x00 && o + 32 < 512 && sec[o + 32] ? -1 : 1;
        }
    return 0;
}

// Loads the twin; returns its data padded to whole clusters (caller frees).
static uint8_t *load_twin(dm_fat *v, const char *twin, dm_fat_dirent *te, uint32_t *ncl, char *why, size_t wl)
{
    if (!dm_fat_lookup(v, twin, te) || (te->attr & DM_ATTR_DIR) || te->size == 0 || te->cluster == 0)
    {
        WHY("The twin file %s is missing or empty too.", twin);
        return NULL;
    }
    *ncl = (te->size + v->cluster_bytes - 1) / v->cluster_bytes;
    if (*ncl > 64)
    {
        WHY("The file is larger than expected.");
        return NULL;
    }
    if (!chain_len(v, te->cluster, *ncl, NULL))
    {
        WHY("The twin file %s is damaged too.", twin);
        return NULL;
    }
    uint8_t *buf = (uint8_t *)calloc(*ncl, v->cluster_bytes);
    if (!buf)
    {
        WHY("Out of memory.");
        return NULL;
    }
    if (dm_fat_read(v, te, 0, buf, te->size) != (int32_t)te->size)
    {
        free(buf);
        WHY("The twin file %s could not be read.", twin);
        return NULL;
    }
    if (data_blank(buf, te->size))
    {
        free(buf);
        WHY("The twin file %s is blank too.", twin);
        return NULL;
    }
    if (!dm_dsi_settings_ok(buf, te->size))
    {
        free(buf);
        WHY("The checksum of the twin file %s is wrong.", twin);
        return NULL;
    }
    return buf;
}

// One rebuild: the file, its twin, and where the twin's contents go.
typedef struct
{
    dm_fat *v;
    dm_changeset *cs;
    const char *path;   // the file to rebuild
    dm_fat_dirent file; // its entry, if there is one
    dm_fat_dirent twin; // the twin's entry
    uint8_t *buf;       // the twin's contents, in whole clusters
    uint32_t ncl;       // how many
    uint32_t *list;     // the clusters that get them
} rebuild;

// Where the entry of a new file goes.
typedef struct
{
    char name[11]; // like "TWLCFG1 DAT"
    char dir[128]; // its folder, "" for the root
    uint32_t lba, off;
} new_entry;

static bool put_cluster(rebuild *r, uint32_t i)
{
    uint32_t lba = dm_fat_clus_lba(r->v, r->list[i]);
    const uint8_t *data = r->buf + (size_t)i * r->v->cluster_bytes;
    for (uint32_t s = 0; s < r->v->sec_per_clus; s++)
        if (!dm_cs_put(r->cs, lba + s, data + s * 512))
            return false;
    return true;
}

// Only a blank (erased) file is rebuilt: a file with contents of its own is never overwritten, even when it differs
// from its twin.
static bool file_is_blank(rebuild *r, char *why, size_t wl)
{
    const dm_fat_dirent *f = &r->file;
    uint8_t *now = (uint8_t *)malloc((size_t)r->ncl * r->v->cluster_bytes);
    if (!now)
    {
        WHY("Out of memory.");
        return false;
    }
    bool blank = dm_fat_read(r->v, f, 0, now, f->size) == (int32_t)f->size && data_blank(now, f->size);
    free(now);
    if (!blank)
        WHY("%s is not blank, so DS Medic leaves it alone.", r->path);
    return blank;
}

// Damaged contents, same size: the twin's contents go into the file's own clusters.
static bool refill_file(rebuild *r, char *why, size_t wl)
{
    const dm_fat_dirent *f = &r->file;
    if (f->attr & DM_ATTR_DIR)
    {
        WHY("%s is a folder.", r->path);
        return false;
    }
    if (f->size != r->twin.size || f->cluster == 0 || !chain_len(r->v, f->cluster, r->ncl, r->list))
    {
        WHY("The damaged file has a different size or layout, so DS Medic leaves it alone.");
        return false;
    }
    if (!file_is_blank(r, why, wl))
        return false;
    for (uint32_t i = 0; i < r->ncl; i++)
        if (!put_cluster(r, i))
        {
            WHY("Out of memory.");
            return false;
        }
    return true;
}

// The name and the folder of a new file. It has to be the twin's folder.
static bool name_and_folder(const rebuild *r, const char *twin, new_entry *e, char *why, size_t wl)
{
    const char *slash = strrchr(r->path, '/');
    const char *tslash = strrchr(twin, '/');
    size_t len = slash ? (size_t)(slash - r->path) : 0;
    if (!slash || !tslash || len != (size_t)(tslash - twin) || strncmp(r->path, twin, len) != 0)
    {
        WHY("The file and its twin are not in the same folder.");
        return false;
    }
    if (!make_83(slash + 1, e->name) || len >= sizeof(e->dir))
    {
        WHY("Unsupported file name.");
        return false;
    }
    memcpy(e->dir, r->path, len);
    e->dir[len] = '\0';
    return true;
}

#define CANNOT_READ -2 // besides what free_entry says

static int free_entry_at(dm_fat *v, uint32_t lba, new_entry *e)
{
    uint8_t sec[512];
    if (!dm_bd_read(v->bd, lba, 1, sec))
        return CANNOT_READ;
    e->lba = lba;
    return free_entry(sec, &e->off);
}

// Looks for a free entry in the folder that starts at cluster c (0: the root).
static int find_free_entry(dm_fat *v, uint32_t c, new_entry *e)
{
    int found = 0;
    if (c == 0 && v->type != DM_FS_FAT32)
    {
        for (uint32_t s = 0; s < v->root_sectors && !found; s++)
            found = free_entry_at(v, v->root_lba + s, e);
        return found;
    }
    if (c == 0)
        c = v->root_cluster;
    for (uint32_t hops = 0; !found && dm_fat_clus_ok(v, c) && hops < 4096; hops++)
    {
        for (uint32_t s = 0; s < v->sec_per_clus && !found; s++)
            found = free_entry_at(v, dm_fat_clus_lba(v, c) + s, e);
        c = dm_fat_next(v, c, 0);
        if (dm_fat_is_eoc(c))
            break;
    }
    return found;
}

// The new entry goes where the file has an empty one, or else into a free one of its folder.
static bool place_entry(rebuild *r, bool empty_entry, new_entry *e, char *why, size_t wl)
{
    dm_fat_dirent folder = { 0 };
    if (e->dir[0] && (!dm_fat_lookup(r->v, e->dir, &folder) || !(folder.attr & DM_ATTR_DIR) || folder.cluster == 0))
    {
        WHY("The folder %s cannot be found.", e->dir);
        return false;
    }
    int found;
    if (empty_entry)
    {
        e->lba = r->file.ent_lba;
        e->off = r->file.ent_off;
        const uint8_t *sec = dm_cs_sector(r->cs, e->lba);
        if (sec)
            memcpy(e->name, sec + e->off, 11); // keep the existing name
        found = sec ? 1 : CANNOT_READ;
    }
    else
        found = find_free_entry(r->v, folder.cluster, e);

    if (found == CANNOT_READ)
        WHY("Read error while planning.");
    else if (found <= 0)
        WHY("The folder %s has no free entry.", e->dir[0] ? e->dir : "/");
    return found > 0;
}

// Clusters for the contents. They have to be free in every copy of the FAT.
static bool take_free_clusters(rebuild *r)
{
    const uint32_t end = r->v->num_clusters + 2;
    uint32_t got = 0;
    for (uint32_t c = 2; c < end && got < r->ncl; c++)
    {
        bool is_free = true;
        for (int k = 0; k < r->v->num_fats && is_free; k++)
            is_free = dm_fat_next(r->v, c, k) == 0;
        if (is_free)
            r->list[got++] = c;
    }
    return got == r->ncl;
}

static bool put_contents(rebuild *r)
{
    for (uint32_t i = 0; i < r->ncl; i++)
    {
        uint32_t next = i + 1 < r->ncl ? r->list[i + 1] : DM_FAT_EOC;
        if (!dm_cs_fat_set(r->cs, r->v, -1, r->list[i], next) || !put_cluster(r, i))
            return false;
    }
    return true;
}

// The twin's entry, with the new name and clusters.
static bool put_entry(rebuild *r, const new_entry *e)
{
    const uint8_t *from = dm_cs_sector(r->cs, r->twin.ent_lba);
    if (!from)
        return false;
    uint8_t ent[32];
    memcpy(ent, from + r->twin.ent_off, 32);
    memcpy(ent, e->name, 11);
    dm_wr16le(ent + 26, (uint16_t)r->list[0]);
    dm_wr16le(ent + 20, r->v->type == DM_FS_FAT32 ? (uint16_t)(r->list[0] >> 16) : 0);
    dm_wr32le(ent + 28, r->twin.size);
    uint8_t *to = dm_cs_sector(r->cs, e->lba);
    if (!to)
        return false;
    memcpy(to + e->off, ent, 32);
    return true;
}

// FAT32: a known count of free clusters (FSInfo) stays in step.
static bool update_free_count(rebuild *r)
{
    dm_fat *v = r->v;
    dm_fsinfo fi;
    if (v->type != DM_FS_FAT32 || !fix_fsinfo_ok(v) || !dm_fat_fsinfo(v, &fi) || !fi.sig_ok ||
        fi.free_count == 0xFFFFFFFFu || fi.free_count < r->ncl)
        return true;
    uint8_t *p = dm_cs_sector(r->cs, v->part_lba + v->fsinfo_sector);
    if (!p)
        return false;
    dm_wr32le(p + 488, fi.free_count - r->ncl);
    return true;
}

// The file is missing, or an empty entry: a new one next to its twin.
static bool create_file(rebuild *r, const char *twin, bool empty_entry, char *why, size_t wl)
{
    new_entry e;
    if (!name_and_folder(r, twin, &e, why, wl) || !place_entry(r, empty_entry, &e, why, wl))
        return false;
    if (!take_free_clusters(r))
    {
        WHY("Not enough free space on the volume.");
        return false;
    }
    if (!put_contents(r))
    {
        WHY("Out of memory.");
        return false;
    }
    if (!put_entry(r, &e) || !update_free_count(r))
    {
        WHY("Read error while planning.");
        return false;
    }
    return true;
}

bool dm_fix_plan_twin(dm_fat *v, dm_changeset *cs, const char *path, const char *twin, bool *creates, char *why,
                      size_t wl)
{
    if (creates)
        *creates = false;
    v->active_copy = 0;
    dm_fat_drop_cache(v);
    rebuild r = { .v = v, .cs = cs, .path = path };
    r.buf = load_twin(v, twin, &r.twin, &r.ncl, why, wl);
    if (!r.buf)
        return false;

    bool ok = false;
    r.list = (uint32_t *)calloc(r.ncl, sizeof(uint32_t));
    if (!r.list)
        WHY("Out of memory.");
    else if (fix_copies_identical(v, why, wl))
    {
        const dm_fat_dirent *f = &r.file;
        bool exists = dm_fat_lookup(v, path, &r.file);
        bool empty_entry = exists && !(f->attr & DM_ATTR_DIR) && f->size == 0 && f->cluster == 0;
        bool create = !exists || empty_entry;
        ok = create ? create_file(&r, twin, empty_entry, why, wl) : refill_file(&r, why, wl);
        if (creates)
            *creates = create && ok;
    }
    free(r.list);
    free(r.buf);
    return ok && !cs->failed;
}

bool dm_fix_check_twin(dm_fat *v, const char *path, const char *twin, char *why, size_t wl)
{
    dm_fat_drop_cache(v);
    dm_fat_dirent te, fe;
    if (!dm_fat_lookup(v, twin, &te) || !dm_fat_lookup(v, path, &fe) || fe.size != te.size)
    {
        WHY("%s is still missing.", path);
        return false;
    }
    uint32_t n = te.size;
    uint8_t *a = (uint8_t *)malloc(n), *b = (uint8_t *)malloc(n);
    bool ok = a && b && dm_fat_read(v, &te, 0, a, n) == (int32_t)n && dm_fat_read(v, &fe, 0, b, n) == (int32_t)n &&
              memcmp(a, b, n) == 0;
    free(a);
    free(b);
    if (!ok)
    {
        WHY("%s does not read back the same as its twin.", path);
        return false;
    }
    return fix_copies_identical(v, why, wl);
}
