// DS Medic - tests with broken data: file systems, on cards and in the NAND.
//
// The data says what to change in a sound test image. DS Medic then checks the
// image and tries each repair on it. What must always be true:
//
//   - a repair that was planned and written passes its own check;
//   - it leaves no more damage than there was;
//   - undoing it gives back exactly what was there, also after a power cut at
//     any moment.
// SPDX-License-Identifier: MIT
#include <fcntl.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>

#include "../unit/rig.h"
#include "dsinand.h"
#include "fatfix.h"
#include "fuzz.h"
#include "photos.h"

// ---- images ---------------------------------------------------------------------------------------

#define MAX_USED 4096

typedef struct
{
    const char *name;
    rig r;
    uint32_t used[MAX_USED]; // the sectors that a check of the sound image reads: changing others shows nothing
    int nused;
} image;

// Notes which sectors are read.
typedef struct
{
    dm_blockdev under;
    image *im;
} noting;

static bool note_read(void *ctx, uint32_t sector, uint32_t count, void *buf)
{
    noting *w = ctx;
    for (uint32_t s = sector; s < sector + count && w->im->nused < MAX_USED; s++)
    {
        int i = 0;
        while (i < w->im->nused && w->im->used[i] != s)
            i++;
        if (i == w->im->nused)
            w->im->used[w->im->nused++] = s;
    }
    return dm_bd_read(&w->under, sector, count, buf);
}

// Opens a test image without reading it all: only the parts that are needed come into memory.
static void open_image(image *im, void (*check)(const dm_blockdev *bd))
{
    rig *r = &im->r;
    MUST(rig_open(r, im->name, false));
    r->img.mem = mmap(NULL, r->img.size, PROT_READ, MAP_PRIVATE, fileno(r->img.f), 0);
    MUST(r->img.mem != MAP_FAILED);
    noting w = { r->bd, im };
    dm_blockdev bd = { note_read, &w, r->bd.num_sectors, NULL };
    check(&bd);
    MUST(im->nused > 0);
}

// Applies the changes that the data orders.
static void damage(image *im, pieces *d)
{
    rig_power_on(&im->r);
    rig_reset(&im->r);
    im->r.img.bad_lo = im->r.img.bad_hi = 0;
    for (int i = 0; i < 48 && d->left; i++)
    {
        uint32_t lba = im->used[take16(d) % im->nused];
        uint16_t at = take16(d);
        uint8_t how = take8(d), b[512];
        MUST(dm_bd_read(&im->r.bd, lba, 1, b));
        size_t off = at & 511, len = DM_MIN((size_t)(how & 63) + 1, 512 - off);
        if (how & 128)
            memset(b + off, take8(d), DM_MIN(len * 8, 512 - off)); // a stretch of the same byte: erased, for example
        else
            take(d, b + off, len);
        cow_store(&im->r.cow, lba, b);
    }
}

// ---- what is on the disk now, to compare with later ------------------------------------------------

typedef struct
{
    uint32_t n;
    uint32_t *lba;
    uint8_t *data;
} copy;

static copy copy_of(const cow_dev *c)
{
    copy k = { c->n, malloc(c->n * sizeof(uint32_t) + 1), malloc((size_t)c->n * 512 + 1) };
    MUST(k.lba && k.data);
    if (c->n)
    {
        memcpy(k.lba, c->lba, c->n * sizeof(uint32_t));
        memcpy(k.data, c->data, (size_t)c->n * 512);
    }
    return k;
}

static void copy_free(copy *k)
{
    free(k->lba);
    free(k->data);
}

// Every sector holds what it held when the copy was made. Only changed sectors are in the lists.
static bool as_before(rig *r, const copy *k)
{
    uint8_t now[512], was[512];
    for (uint32_t i = 0; i < r->cow.n; i++)
    {
        MUST(dm_bd_read(&r->cow.base, r->cow.lba[i], 1, was));
        if (i < k->n)
        {
            MUST(k->lba[i] == r->cow.lba[i]); // the lists only grow
            memcpy(was, k->data + (size_t)i * 512, 512);
        }
        memcpy(now, r->cow.data + (size_t)i * 512, 512);
        if (memcmp(now, was, 512) != 0)
            return false;
    }
    return true;
}

// ---- repairs ----------------------------------------------------------------------------------------

typedef enum
{
    SYNC,
    DIRTY,
    FSINFO,
    BACKUP_BOOT,
    LOST,
    TWIN,
    REPAIRS
} repair;

typedef struct
{
    int src;
    uint32_t nsec, src_err, freed;
    bool creates;
} numbers;

static const char k_file[] = "/shared1/TWLCFG0.dat", k_twin[] = "/shared1/TWLCFG1.dat";

static bool plan(repair what, dm_fat *v, dm_changeset *cs, numbers *n, char why[320])
{
    switch (what)
    {
    case SYNC:
        return dm_fix_plan_fat_sync(v, cs, &n->src, &n->nsec, &n->src_err, NULL, NULL, why, 320);
    case DIRTY:
        return dm_fix_plan_dirty(v, cs, NULL, NULL, why, 320);
    case FSINFO:
        return dm_fix_plan_fsinfo(v, cs, why, 320);
    case BACKUP_BOOT:
        return dm_fix_plan_backup_boot(v, cs, why, 320);
    case LOST:
        return dm_fix_plan_lost(v, cs, &n->freed, NULL, NULL, why, 320);
    default:
        return dm_fix_plan_twin(v, cs, k_file, k_twin, &n->creates, why, 320);
    }
}

static bool passes(repair what, dm_fat *v, const numbers *n, char why[320])
{
    switch (what)
    {
    case SYNC:
        return dm_fix_check_fat_sync(v, n->src_err, why, 320);
    case DIRTY:
        return dm_fix_check_dirty(v, why, 320);
    case FSINFO:
        return dm_fix_check_fsinfo(v, why, 320);
    case BACKUP_BOOT:
        return dm_fix_check_backup_boot(v, why, 320);
    case LOST:
        return dm_fix_check_lost(v, why, 320);
    default:
        return dm_fix_check_twin(v, k_file, k_twin, why, 320);
    }
}

static uint32_t damage_seen(dm_fat *v, int copy_no)
{
    dm_chk_opts o = { 0 };
    dm_chk_result res;
    v->active_copy = (uint8_t)copy_no;
    dm_fat_drop_cache(v);
    MUST(dm_fat_check(v, &o, &res));
    v->active_copy = 0;
    dm_fat_drop_cache(v);
    return dm_chk_errors(&res);
}

static void try_repair(rig *r, repair what, uint32_t part_lba, uint32_t part_sectors, uint8_t cut, uint32_t cut_at)
{
    char why[320] = "";
    numbers num = { 0 };
    dm_fat *v = calloc(1, sizeof(*v));
    MUST(v != NULL);
    if (dm_fat_mount(v, &r->bd, part_lba, part_sectors) != DM_FAT_OK)
    {
        free(v);
        return;
    }
    dm_changeset cs;
    dm_cs_init(&cs, &r->bd);
    copy before = copy_of(&r->cow);
    bool planned = plan(what, v, &cs, &num, why);
    MUST(as_before(r, &before)); // planning writes nothing
    MUST(planned || why[0]);     // a refusal says why
    if (planned)
    {
        uint32_t errors = damage_seen(v, what == SYNC ? num.src : 0);
        MUST(dm_cs_changes(&cs) <= cs.n);
        dm_tx_report rep;
        if (cut & 1)
            r->cow.cut_at = r->cow.writes + 1 + cut_at % (cs.n + 1), r->cow.tear = (cut & 4) != 0;
        else if (cut & 2)
            r->jcut_at = r->jwrites + 1 + cut_at % (cs.n + 8);
        dm_tx_result res = rig_apply(r, &cs, v, DM_DEV_CARD, &rep);
        bool cut_off = r->cow.dead;
        rig_power_on(r);
        if (cut_off)
        {
            // The next start finds the journal and puts everything back, or there is nothing to put back.
            uint32_t state = rig_jstate(r);
            if (dm_jstate_pending(state))
            {
                res = rig_undo(r, &rep);
                MUST(res == DM_TX_ROLLED_BACK || res == DM_TX_NOCHANGE);
            }
            if (state != DM_J_DONE)
                MUST(as_before(r, &before));
        }
        else if (res == DM_TX_OK)
        {
            memset(v, 0, sizeof(*v));
            MUST(dm_fat_mount(v, &r->bd, part_lba, part_sectors) == DM_FAT_OK);
            why[0] = 0;
            if (!passes(what, v, &num, why))
            {
                fprintf(stderr, "repair %d does not pass its own check: %s\n", what, why);
                abort();
            }
            MUST(damage_seen(v, 0) <= errors);
            res = rig_undo(r, &rep);
            MUST(res == DM_TX_ROLLED_BACK || res == DM_TX_NOCHANGE);
            MUST(as_before(r, &before));
        }
        else
        {
            // refused (outside the partition, too many sectors), or nothing to change
            MUST(res == DM_TX_ABORTED || res == DM_TX_NOCHANGE);
            MUST(as_before(r, &before));
        }
    }
    copy_free(&before);
    dm_cs_free(&cs);
    free(v);
    memset(r->jmem, 0, 512);
}

// ---- a memory card ------------------------------------------------------------------------------------

static bool to_the_end(void *ctx, int pct, const char *what)
{
    (void)ctx;
    MUST(pct >= -1 && pct <= 100 && what != NULL);
    return true;
}

// Looks at everything, as Card Health does, and opens files as the rest of DS Medic does.
static void look_at_card(const dm_blockdev *bd)
{
    dm_fat *v = calloc(1, sizeof(*v));
    dm_mbr mbr;
    MUST(v != NULL);
    if (dm_fat_mount_auto(v, bd, &mbr) == DM_FAT_OK)
    {
        dm_section s;
        sec_init(&s, "storage", "Card", 20);
        dm_fat_describe(v, &s);
        dm_fsinfo fi;
        dm_fat_fsinfo(v, &fi);
        bool clean, sound;
        dm_fat_dirty_flags(v, &clean, &sound);
        dm_fat_backup_boot_ok(v);
        for (int c = 1; c < v->num_fats && c < 4; c++)
            dm_fat_compare_copies(v, c, to_the_end, NULL);
        dm_fat_usage u;
        dm_fat_count(v, &u, to_the_end, NULL);
        dm_chk_opts o = { .cb = to_the_end };
        dm_chk_result r;
        MUST(dm_fat_check(v, &o, &r));
        dm_chk_report(&r, &s, true);
        look_at_section(&s);

        dm_fat_dir *dir = calloc(1, sizeof(*dir));
        dm_fat_dirent e;
        MUST(dir != NULL);
        uint8_t buf[700];
        if (dm_fat_opendir(v, 0, dir))
            for (int i = 0; i < 200 && dm_fat_readdir(dir, &e) == 1; i++)
            {
                MUST(strlen(e.name) < sizeof(e.name) && strlen(e.short_name) < sizeof(e.short_name));
                char path[140];
                snprintf(path, sizeof(path), "/%s", e.name);
                dm_fat_dirent again;
                dm_fat_lookup(v, path, &again);
                if (!(e.attr & DM_ATTR_DIR))
                {
                    int32_t got = dm_fat_read(v, &e, e.size / 2, buf, sizeof(buf));
                    MUST(got <= (int32_t)sizeof(buf));
                    dm_fat_file f;
                    dm_fat_fopen(v, &e, &f);
                    for (int k = 0; k < 20 && dm_fat_fread(&f, buf, sizeof(buf)) > 0; k++)
                        ;
                }
            }
        free(dir);
    }
    free(v);
}

void fuzz_card(const uint8_t *data, size_t n)
{
    static image im[] = { { .name = "fat12.img" }, { .name = "fat16.img" }, { .name = "fat32_small.img" },
                          { .name = "exfat.img" } };
    static bool opened;
    if (!opened)
        for (size_t i = 0; i < sizeof(im) / sizeof(im[0]); i++)
            open_image(&im[i], look_at_card);
    opened = true;

    pieces d = { data, n };
    uint8_t which = take8(&d), cut = take8(&d);
    uint16_t cut_at = take16(&d);
    image *m = &im[which % (sizeof(im) / sizeof(im[0]))];
    damage(m, &d);
    look_at_card(&m->r.bd);
    dm_fat *v = calloc(1, sizeof(*v));
    MUST(v != NULL);
    if (dm_fat_mount_auto(v, &m->r.bd, NULL) == DM_FAT_OK)
        for (int what = 0; what < REPAIRS; what++)
            try_repair(&m->r, (repair)what, v->part_lba, v->part_sectors, cut, cut_at);
    free(v);
}

// ---- the NAND of a DSi ----------------------------------------------------------------------------------

static bool one_photo(void *ctx, const char *folder, const dm_fat_dirent *photo)
{
    int *n = ctx;
    char name[40];
    dm_photo_name(name, sizeof(name), photo->name, ++*n, *n & 3);
    MUST(name[0] && strlen(name) < sizeof(name) && !strpbrk(name, "/\\:*?\"<>|"));
    MUST(folder[0] && !strpbrk(folder, "/\\:*?\"<>|"));
    return true;
}

static dm_nand *look_at_nand(const dm_blockdev *bd, uint8_t how)
{
    dm_nand *nd = malloc(sizeof(*nd));
    dm_nand_opts o = { .verify_hashes = how & 1, .include_dsiware = how & 2, .run_chkdsk = !(how & 4),
                       .compare_fats = !(how & 8), .cb = to_the_end };
    MUST(nd != NULL);
    MUST(dm_nand_analyze(nd, bd, NULL, &o));
    dm_section h, info;
    sec_init(&h, "nand", "NAND Health", 30);
    sec_init(&info, "nandinfo", "NAND info", 0);
    dm_nand_report(nd, &h, &info, (how & 16) != 0);
    if (how & 16)
        for (int i = 0; i < info.nlines && nd->serial[0]; i++)
            MUST(!strstr(info.lines[i].text, nd->serial)); // the serial number stays hidden
    look_at_section(&h);
    look_at_section(&info);

    dm_nand_ident id;
    dm_nand_identity(bd, &id);
    MUST(id.language < 8 && id.color < 16);
    MUST(dm_nand_used(bd) <= bd->num_sectors);
    dm_fat *v = calloc(1, sizeof(*v));
    MUST(v != NULL);
    int count = 0;
    if (dm_photos_mount(v, bd) == DM_FAT_OK)
        dm_photos_each(v, one_photo, &count);
    free(v);
    return nd;
}

static void look_at_all_of_nand(const dm_blockdev *bd)
{
    free(look_at_nand(bd, 3));
}

void fuzz_nand(const uint8_t *data, size_t n)
{
    static image im[] = { { .name = "dsinand.img" }, { .name = "dsinand_unl.img" } };
    static bool opened;
    if (!opened)
        for (size_t i = 0; i < sizeof(im) / sizeof(im[0]); i++)
            open_image(&im[i], look_at_all_of_nand);
    opened = true;

    pieces d = { data, n };
    uint8_t how = take8(&d), cut = take8(&d);
    uint16_t cut_at = take16(&d);
    image *m = &im[how >> 7];
    damage(m, &d);
    dm_nand *nd = look_at_nand(&m->r.bd, how);
    const dm_fat *part[2] = { nd->main_rc == DM_FAT_OK ? &nd->main : NULL, nd->photo_rc == DM_FAT_OK ? &nd->photo : NULL };
    for (int i = 0; i < 2; i++)
        if (part[i])
        {
            try_repair(&m->r, SYNC, part[i]->part_lba, part[i]->part_sectors, cut, cut_at);
            if (i == 0)
                try_repair(&m->r, TWIN, part[i]->part_lba, part[i]->part_sectors, cut, cut_at);
        }
    free(nd);
}
