// DS Medic - DSi NAND health analysis.
// SPDX-License-Identifier: MIT
#include "dsinand.h"
#include "lang.h"

#include <stdio.h>
#include <stdlib.h>

#include "console.h"
#include "hash.h"
#include "photos.h"

static const struct
{
    char code[4];
    const char *name;
} known_titles[] = {
    { "HNA", "System Menu" },  { "HNB", "System Settings" }, { "HNC", "Wi-Fi Firmware" },
    { "HND", "DS Download Play" }, { "HNE", "PictoChat" },  { "HNF", "DSi Shop" },
    { "HNG", "DSi Browser" },  { "HNH", "DS Cart Whitelist" }, { "HNI", "DSi Camera" },
    { "HNJ", "Nintendo Zone" }, { "HNK", "DSi Sound" },     { "HNL", "Version Data" },
};

const char *dm_title_name(uint32_t tid_high, uint32_t tid_low, char *buf, size_t len)
{
    char code[5];
    for (int i = 0; i < 4; i++)
    {
        uint8_t ch = (uint8_t)(tid_low >> (24 - i * 8));
        code[i] = (ch >= 0x20 && ch < 0x7F) ? (char)ch : '?';
    }
    code[4] = '\0';
    for (size_t i = 0; i < DM_ARRAY_LEN(known_titles); i++)
    {
        if (memcmp(code, known_titles[i].code, 3) == 0)
        {
            phrase(buf, len, "%s (%c)", known_titles[i].name, code[3]);
            return buf;
        }
    }
    if (tid_high == 0x00030004)
        phrase(buf, len, "DSiWare %s", code);
    else
        phrase(buf, len, "Title %s", code);
    return buf;
}

bool dm_tmd_parse(const uint8_t *t, uint32_t size, uint64_t *tid, uint16_t *ver, uint16_t *ncont, uint32_t *cid,
                  uint64_t *csize, uint8_t sha1[20])
{
    if (size < 0x208)
        return false;
    if (dm_rd32be(t) != 0x00010001) // RSA-2048 SHA-1 signature type
        return false;
    *tid = dm_rd64be(t + 0x18C);
    *ver = dm_rd16be(t + 0x1DC);
    *ncont = dm_rd16be(t + 0x1DE);
    *cid = dm_rd32be(t + 0x1E4);
    *csize = dm_rd64be(t + 0x1EC);
    memcpy(sha1, t + 0x1F4, 20);
    return *ncont >= 1;
}

void dm_unlaunch_detect(const uint8_t *tmd, uint32_t size, dm_unlaunch *u)
{
    // Facts from the NAND Title Manager source: the classic Unlaunch install
    // grows the launcher's title.tmd beyond 520 bytes; known launcher-patch
    // markers identify the version. The "safe" installer keeps 520 bytes and
    // changes TMD byte 0x190 to 0x47.
    static const struct
    {
        uint32_t off, val;
        const char *ver;
    } marks[] = {
        { 0xE439, 0x382E3176, "1.8" },
        { 0xB07C, 0x17484E41, "1.9" },
        { 0xB099, 0x17484E41, "2.0" },
        { 0xB079, 0x484E1841, "2.0 (patched)" },
    };
    memset(u, 0, sizeof(*u));
    if (size > 520)
    {
        u->installed = true;
        dm_strlcpy(u->version, "unknown", sizeof(u->version));
        for (size_t i = 0; i < DM_ARRAY_LEN(marks); i++)
        {
            if (marks[i].off + 4 <= size && dm_rd32le(tmd + marks[i].off) == marks[i].val)
            {
                u->patches = true;
                dm_strlcpy(u->version, marks[i].ver, sizeof(u->version));
                break;
            }
        }
    }
    else if (size >= 0x191 && tmd[0x190] == 0x47)
    {
        u->installed = true;
        u->patches = true;
        u->safe_install = true;
        dm_strlcpy(u->version, "safe install", sizeof(u->version));
    }
}

static bool progress(const dm_nand_opts *o, int pct, const char *what)
{
    return !(o && o->cb) || o->cb(o->ctx, pct, what);
}

static bool read_small(dm_fat *v, const char *path, uint8_t *buf, uint32_t cap, uint32_t *size)
{
    dm_fat_dirent e;
    if (!dm_fat_lookup(v, path, &e) || (e.attr & DM_ATTR_DIR))
        return false;
    *size = e.size;
    uint32_t n = DM_MIN(e.size, cap);
    return dm_fat_read(v, &e, 0, buf, n) == (int32_t)n;
}

static bool is_hex8(const char *s)
{
    if (strlen(s) != 8)
        return false;
    for (int i = 0; i < 8; i++)
        if (!((s[i] >= '0' && s[i] <= '9') || (s[i] >= 'a' && s[i] <= 'f') || (s[i] >= 'A' && s[i] <= 'F')))
            return false;
    return true;
}

// ---------------------------------------------------------------------------
// NARC archives and the Version Data title

bool dm_narc_find(const uint8_t *d, uint32_t size, const char *name, uint32_t *off, uint32_t *len)
{
    if (size < 0x10 || memcmp(d, "NARC", 4) != 0)
        return false;
    uint32_t hs = dm_rd16le(d + 0x0C);
    if (hs < 0x10 || hs + 12 > size)
        return false;
    // BTAF: file allocation table
    const uint8_t *fat = d + hs;
    if (memcmp(fat, "BTAF", 4) != 0)
        return false;
    uint32_t fat_size = dm_rd32le(fat + 4);
    uint32_t nfiles = dm_rd16le(fat + 8);
    if (fat_size < 12 + nfiles * 8 || hs + fat_size + 8 > size)
        return false;
    // BTNF: file name table
    const uint8_t *fnt = fat + fat_size;
    if (memcmp(fnt, "BTNF", 4) != 0)
        return false;
    uint32_t fnt_size = dm_rd32le(fnt + 4);
    if (fnt_size < 16 || (uint32_t)(fnt - d) + fnt_size + 8 > size)
        return false;
    const uint8_t *img = fnt + fnt_size;
    if (memcmp(img, "GMIF", 4) != 0)
        return false;
    uint32_t data0 = (uint32_t)(img - d) + 8;
    const uint8_t *tab = fnt + 8;
    uint32_t tab_size = fnt_size - 8;
    uint32_t sub = dm_rd32le(tab);
    uint32_t id = dm_rd16le(tab + 4);
    size_t nl = strlen(name);
    // root folder entries: length byte, name (folders add a 2-byte id)
    for (uint32_t p = sub; p < tab_size;)
    {
        uint8_t t = tab[p++];
        if (t == 0)
            break;
        uint32_t l = t & 0x7F;
        if (p + l > tab_size)
            return false;
        if (t & 0x80)
        {
            p += l + 2; // a sub-folder: not searched
            continue;
        }
        if (l == nl && memcmp(tab + p, name, nl) == 0)
        {
            if (id >= nfiles)
                return false;
            uint32_t a = dm_rd32le(fat + 12 + id * 8), b = dm_rd32le(fat + 16 + id * 8);
            if (b < a || data0 + b > size)
                return false;
            *off = data0 + a;
            *len = b - a;
            return true;
        }
        p += l;
        id++;
    }
    return false;
}

bool dm_verdata_parse(const uint8_t *app, uint32_t size, char *out, size_t outlen, int *major, int *minor)
{
    if (outlen)
        out[0] = '\0';
    // 80h bytes of RSA signature, then the NARC (also accepted without it)
    static const uint32_t starts[2] = { 0x80, 0 };
    for (int i = 0; i < 2; i++)
    {
        uint32_t s0 = starts[i], off, len;
        if (size <= s0 || !dm_narc_find(app + s0, size - s0, "version.bin", &off, &len) || len < 6)
            continue;
        const uint8_t *v = app + s0 + off;
        char str[16];
        dm_utf16_to_ascii(str, sizeof(str), v + 4, DM_MIN((len - 4) / 2, 14u));
        size_t n = strlen(str);
        if (n < 3 || str[0] < '0' || str[0] > '9' || !dm_is_printable_ascii((const uint8_t *)str, n))
            continue;
        if (major)
            *major = dm_rd16le(v);
        if (minor)
            *minor = dm_rd16le(v + 2);
        dm_strlcpy(out, str, outlen);
        return true;
    }
    return false;
}

// Version Data title (0003000F-484E4Cxx): reads its content's version.bin.
static bool is_verdata(uint32_t high, uint32_t low)
{
    return high == 0x0003000F && (low >> 8) == 0x484E4C;
}

static bool read_verdata(dm_fat *v, const dm_fat_dirent *app, uint8_t *buf, uint32_t bufsz, char *out, size_t outlen)
{
    uint32_t want = DM_MIN(app->size, bufsz);
    if (want < 0x90 || dm_fat_read(v, app, 0, buf, want) != (int32_t)want)
        return false;
    return dm_verdata_parse(buf, want, out, outlen, NULL, NULL);
}

// false = stopped by the user. pct, what: the progress to show; a large title takes a while.
static bool check_title(dm_nand *n, dm_title *t, const char *dir, const dm_nand_opts *o, uint8_t *buf, uint32_t bufsz,
                        int pct, const char *what)
{
    char path[96];
    snprintf(path, sizeof(path), "%s/content/title.tmd", dir);
    dm_fat_dirent e;
    if (!dm_fat_lookup(&n->main, path, &e))
        return true;
    t->tmd_size = e.size;
    uint32_t want = DM_MIN(e.size, bufsz);
    if (dm_fat_read(&n->main, &e, 0, buf, want) != (int32_t)want)
        return true;
    uint64_t tid;
    uint32_t cid;
    uint8_t sha[20];
    if (!dm_tmd_parse(buf, want, &tid, &t->version, &t->num_contents, &cid, &t->content_size, sha))
        return true;
    t->unlaunch_safe_marker = want >= 0x191 && buf[0x190] == 0x47;
    t->tmd_ok = (uint32_t)(tid >> 32) == t->tid_high && ((uint32_t)tid == t->tid_low || t->unlaunch_safe_marker);
    if ((t->tid_high == 0x00030017) && (t->tid_low >> 8) == 0x484E41)
    {
        n->launcher_found = true;
        dm_unlaunch_detect(buf, want, &n->unl);
    }
    snprintf(path, sizeof(path), "%s/content/%08lx.app", dir, (unsigned long)cid);
    dm_fat_dirent c;
    if (!dm_fat_lookup(&n->main, path, &c))
        return true;
    t->content_present = true;
    t->file_size = c.size;
    t->size_ok = (uint64_t)c.size == t->content_size;
    // System Menu version: prefer the Version Data of the console's own region
    if (is_verdata(t->tid_high, t->tid_low) &&
        (!n->sysver[0] || (n->hwinfo_ok && (t->tid_low & 0xFF) == (n->launcher_tid & 0xFF))))
    {
        char ver[16];
        if (read_verdata(&n->main, &c, buf, bufsz, ver, sizeof(ver)))
            dm_strlcpy(n->sysver, ver, sizeof(n->sysver));
    }
    bool want_hash = o && o->verify_hashes && (t->is_system || o->include_dsiware);
    if (!want_hash || !t->size_ok)
        return true;
    dm_sha1_ctx sc;
    dm_sha1_init(&sc);
    dm_fat_file f;
    dm_fat_fopen(&n->main, &c, &f);
    uint32_t total = 0;
    while (total < c.size)
    {
        if (total && !progress(o, pct, what))
            return false;
        int32_t r = dm_fat_fread(&f, buf, bufsz);
        if (r <= 0)
        {
            t->read_error = true;
            return true;
        }
        dm_sha1_update(&sc, buf, (size_t)r);
        total += (uint32_t)r;
    }
    uint8_t got[20];
    dm_sha1_final(&sc, got);
    t->hash_checked = true;
    t->hash_ok = memcmp(got, sha, 20) == 0;
    return true;
}

// false = stopped by the user: the titles not looked at yet are not damaged.
static bool scan_titles(dm_nand *n, const dm_nand_opts *o)
{
    bool ok = true;
    enum
    {
        BUFSZ = 64 * 1024
    };
    uint8_t *buf = (uint8_t *)malloc(BUFSZ);
    if (!buf)
        return true;
    dm_fat_dirent troot;
    if (!dm_fat_lookup(&n->main, "/title", &troot) || !(troot.attr & DM_ATTR_DIR))
    {
        free(buf);
        return true;
    }
    dm_fat_dir *cats = (dm_fat_dir *)malloc(sizeof(dm_fat_dir));
    dm_fat_dir *tids = (dm_fat_dir *)malloc(sizeof(dm_fat_dir));
    if (!cats || !tids)
        goto out;
    // First pass: collect titles
    dm_fat_opendir(&n->main, troot.cluster, cats);
    dm_fat_dirent ce, te;
    while (dm_fat_readdir(cats, &ce) == 1)
    {
        if (!(ce.attr & DM_ATTR_DIR) || !is_hex8(ce.name))
            continue;
        uint32_t high = (uint32_t)strtoul(ce.name, NULL, 16);
        dm_fat_opendir(&n->main, ce.cluster, tids);
        while (dm_fat_readdir(tids, &te) == 1)
        {
            if (!(te.attr & DM_ATTR_DIR) || !is_hex8(te.name) || n->ntitles >= DM_NAND_MAX_TITLES)
                continue;
            dm_title *t = &n->titles[n->ntitles++];
            memset(t, 0, sizeof(*t));
            t->tid_high = high;
            t->tid_low = (uint32_t)strtoul(te.name, NULL, 16);
            t->is_system = high != 0x00030004;
            dm_title_name(t->tid_high, t->tid_low, t->name, sizeof(t->name));
            if (high == 0x00030004)
                n->n_dsiware++;
            else
                n->n_system++;
        }
    }
    // Second pass: TMDs and contents (system titles first)
    for (int pass = 0; pass < 2; pass++)
    {
        for (int i = 0; i < n->ntitles; i++)
        {
            dm_title *t = &n->titles[i];
            if (t->is_system != (pass == 0))
                continue;
            char dir[48];
            snprintf(dir, sizeof(dir), "/title/%08lx/%08lx", (unsigned long)t->tid_high, (unsigned long)t->tid_low);
            char what[48];
            phrase(what, sizeof(what), "Verifying %s", t->name);
            int pct = 40 + i * 50 / (n->ntitles ? n->ntitles : 1);
            if (!progress(o, pct, what) || !check_title(n, t, dir, o, buf, BUFSZ, pct, what))
            {
                ok = false;
                goto out;
            }
        }
    }
out:
    free(cats);
    free(tids);
    free(buf);
    return ok;
}

// The folder check of a partition, as the part lo..hi of the whole progress. false = stopped by the user.
typedef struct
{
    const dm_nand_opts *o;
    int lo, hi;
} part_progress;

static bool part_cb(void *ctx, int pct, const char *what)
{
    const part_progress *p = ctx;
    return pct >= 100 || progress(p->o, p->lo + pct * (p->hi - p->lo) / 100, what);
}

static bool check_folders(dm_fat *v, const dm_nand_opts *o, int lo, int hi, dm_chk_result *r, bool *ran)
{
    part_progress p = { o, lo, hi };
    dm_chk_opts co = { 0 };
    co.cb = part_cb;
    co.ctx = &p;
    *ran = dm_fat_check(v, &co, r);
    return !r->cancelled;
}

bool dm_nand_analyze(dm_nand *n, const dm_blockdev *bd, const uint8_t *raw0, const dm_nand_opts *o)
{
    memset(n, 0, sizeof(*n));
    n->bd = bd;
    n->total_sectors = bd->num_sectors;
    n->main_rc = n->photo_rc = DM_FAT_E_NOFS;
    if (raw0 && memcmp(raw0 + 0x100, "NCSD", 4) == 0)
    {
        n->is_3ds = true;
        return true;
    }
    if (!progress(o, 0, "Reading partition table"))
        return false;
    uint8_t s[512];
    if (!dm_bd_read(bd, 0, 1, s))
        return true;
    n->mbr_ok = dm_mbr_parse(s, &n->mbr);
    n->boot_code_zero = true;
    for (int i = 0; i < 0x1BE; i++)
        if (s[i])
            n->boot_code_zero = false;
    n->mbr_layout_ok = n->mbr_ok && n->mbr.p[0].lba == DM_DSI_P0_LBA && n->mbr.p[0].sectors == DM_DSI_P0_SIZE &&
                       n->mbr.p[0].type == 0x06 && n->mbr.p[1].lba == DM_DSI_P1_LBA &&
                       n->mbr.p[1].sectors == DM_DSI_P1_SIZE && n->mbr.p[1].type == 0x06;

    // Mount by the real table when present, else fall back to the known layout.
    uint32_t p0 = DM_DSI_P0_LBA, p0n = DM_DSI_P0_SIZE, p1 = DM_DSI_P1_LBA, p1n = DM_DSI_P1_SIZE;
    if (n->mbr_ok && n->mbr.p[0].type && n->mbr.p[0].sectors)
    {
        p0 = n->mbr.p[0].lba;
        p0n = n->mbr.p[0].sectors;
    }
    if (n->mbr_ok && n->mbr.p[1].type && n->mbr.p[1].sectors)
    {
        p1 = n->mbr.p[1].lba;
        p1n = n->mbr.p[1].sectors;
    }
    n->main_rc = dm_fat_mount(&n->main, bd, p0, p0n);
    n->photo_rc = dm_fat_mount(&n->photo, bd, p1, p1n);

    if (n->main_rc == DM_FAT_OK)
    {
        if (!progress(o, 5, "Counting free space"))
            return false;
        n->main_usage_ok = dm_fat_count(&n->main, &n->main_usage, NULL, NULL);
        n->main_fatdiff = (o && o->compare_fats) ? dm_fat_compare_copies(&n->main, 1, NULL, NULL) : -2;

        // HWINFO_S.dat
        uint8_t hw[0xA4];
        uint32_t sz = 0;
        if (read_small(&n->main, "/sys/HWINFO_S.dat", hw, sizeof(hw), &sz) && sz >= sizeof(hw))
        {
            n->hwinfo_ok = true;
            n->region = hw[0x90];
            memcpy(n->serial, hw + 0x91, 12);
            n->serial[12] = '\0';
            for (int i = 0; i < 12; i++)
                if (n->serial[i] && (n->serial[i] < 0x20 || n->serial[i] > 0x7E))
                    n->serial[i] = '?';
            n->launcher_tid = dm_rd32le(hw + 0xA0);
            n->region_letter = (char)(n->launcher_tid & 0xFF);
        }

        // System files
        static const struct
        {
            const char *path;
            bool required;
        } files[] = {
            { "/sys/HWINFO_S.dat", true },    { "/sys/HWINFO_N.dat", true }, { "/sys/TWLFontTable.dat", true },
            { "/sys/cert.sys", true },        { "/shared1/TWLCFG0.dat", true }, { "/shared1/TWLCFG1.dat", true },
            { "/sys/HWID.sgn", false },       { "/shared2/0000", false },
        };
        uint8_t probe[512];
        for (size_t i = 0; i < DM_ARRAY_LEN(files); i++)
        {
            dm_sysfile *f = &n->sys[n->nsys++];
            memset(f, 0, sizeof(*f));
            f->path = files[i].path;
            f->required = files[i].required;
            dm_fat_dirent e;
            if (dm_fat_lookup(&n->main, f->path, &e) && !(e.attr & DM_ATTR_DIR))
            {
                f->present = true;
                f->size = e.size;
                uint32_t m = DM_MIN(e.size, (uint32_t)sizeof(probe));
                if (m == 0)
                    f->blank = true;
                else if (dm_fat_read(&n->main, &e, 0, probe, m) == (int32_t)m)
                {
                    bool z = true, ff = true;
                    for (uint32_t k = 0; k < m; k++)
                    {
                        z &= probe[k] == 0;
                        ff &= probe[k] == 0xFF;
                    }
                    f->blank = z || ff;
                }
            }
        }
        dm_fat_dirent e;
        if (dm_fat_lookup(&n->main, "/sys/dev.kp", &e))
        {
            n->devkp_present = true;
            n->devkp_size = e.size;
        }
        if (dm_fat_lookup(&n->main, "/sys/log/sysmenu.log", &e) && !(e.attr & DM_ATTR_DIR))
        {
            n->sysmenu_log_size = e.size;
            uint32_t m = DM_MIN(e.size, 32768u);
            char *lb = (char *)malloc(m + 1);
            if (lb && dm_fat_read(&n->main, &e, 0, lb, m) == (int32_t)m)
            {
                lb[m] = '\0';
                char *line = lb;
                for (uint32_t k = 0; k <= m; k++)
                {
                    if (lb[k] == '\n' || lb[k] == '\0')
                    {
                        char save = lb[k];
                        lb[k] = '\0';
                        size_t len = strlen(line);
                        while (len && (line[len - 1] == '\r' || line[len - 1] == ' '))
                            line[--len] = '\0';
                        if (len)
                        {
                            n->sysmenu_log_lines++;
                            size_t o2 = 0;
                            for (size_t q = 0; q < len && o2 + 1 < sizeof(n->sysmenu_log_last); q++)
                                n->sysmenu_log_last[o2++] =
                                    ((uint8_t)line[q] >= 0x20 && (uint8_t)line[q] < 0x7F) ? line[q] : '.';
                            n->sysmenu_log_last[o2] = '\0';
                        }
                        lb[k] = save;
                        line = lb + k + 1;
                        if (save == '\0')
                            break;
                    }
                }
            }
            free(lb);
        }

        if (!progress(o, 30, "Scanning titles"))
            return false;
        if (!scan_titles(n, o))
            return false;

        if (o && o->run_chkdsk)
        {
            if (!progress(o, 90, "Checking system partition"))
                return false;
            if (!check_folders(&n->main, o, 90, 96, &n->main_chk, &n->main_chk_ran))
                return false;
        }
    }
    if (n->photo_rc == DM_FAT_OK)
    {
        n->photo_usage_ok = dm_fat_count(&n->photo, &n->photo_usage, NULL, NULL);
        n->photo_fatdiff = (o && o->compare_fats) ? dm_fat_compare_copies(&n->photo, 1, NULL, NULL) : -2;
        n->photo_count = (uint32_t)DM_MAX(dm_photos_each(&n->photo, NULL, NULL), 0);
        if (o && o->run_chkdsk)
        {
            if (!progress(o, 96, "Checking photo partition"))
                return false;
            if (!check_folders(&n->photo, o, 96, 100, &n->photo_chk, &n->photo_chk_ran))
                return false;
        }
    }
    progress(o, 100, "Done");
    return true;
}

uint32_t dm_nand_used(const dm_blockdev *bd)
{
    if (bd->num_sectors == DM_DSI_NAND_240 || bd->num_sectors == DM_DSI_NAND_245)
        return bd->num_sectors;
    uint32_t end = 0;
    uint8_t s[512];
    dm_mbr m;
    if (dm_bd_read(bd, 0, 1, s) && dm_mbr_parse(s, &m))
        for (int i = 0; i < 4; i++)
            if (m.p[i].type && m.p[i].sectors && m.p[i].lba + m.p[i].sectors > end)
                end = m.p[i].lba + m.p[i].sectors;
    // no partition table, or nonsense in it
    if (end < DM_DSI_P1_LBA + DM_DSI_P1_SIZE || end > DM_DSI_NAND_245)
        end = DM_DSI_NAND_240;
    return bd->num_sectors && bd->num_sectors < end ? bd->num_sectors : end;
}

static void mask_serial(const char *in, char *out, size_t len, bool privacy)
{
    if (!privacy)
    {
        dm_strlcpy(out, in, len);
        return;
    }
    size_t l = strlen(in), o = 0;
    for (size_t i = 0; i < l && o + 1 < len; i++)
        out[o++] = i < 2 ? in[i] : '*';
    out[o] = '\0';
}

void dm_nand_report(const dm_nand *n, dm_section *h, dm_section *info, bool privacy)
{
    char a[24], b[24];
    if (n->is_3ds)
    {
        if (h)
        {
            sec_info(h, "3DS TWL NAND (NCSD) detected");
            sec_note(h, "DSi NAND checks do not apply to the 3DS.");
            sec_unscored(h);
        }
        if (info)
            sec_kv(info, ST_NONE, "NAND", "3DS NCSD layout");
        return;
    }

    if (h)
    {
        // Size
        uint32_t sec = n->total_sectors;
        dm_fmt_size(a, sizeof(a), (uint64_t)sec * 512);
        if (sec == 0)
            sec_info(h, "eMMC size unknown");
        else if (sec == DM_DSI_NAND_240 || sec == DM_DSI_NAND_245)
            sec_pass(h, "eMMC size %s (standard)", a);
        else
            sec_info(h, "eMMC size %s (non-standard)", a);

        // Partition table
        if (!n->mbr_ok)
            sec_fail(h, 40, "Partition table unreadable (no 55AA signature)");
        else if (!n->mbr_layout_ok)
        {
            sec_fail(h, 35, "Partition table differs from the DSi layout");
            sec_note(h, "A damaged MBR stops the DSi from booting.");
        }
        else
            sec_pass(h, "Partition table matches the DSi layout");
        if (n->mbr_ok && !n->boot_code_zero)
            sec_warn(h, 5, "MBR boot area is not empty (unusual)");

        // Main partition
        if (n->main_rc != DM_FAT_OK)
        {
            sec_fail(h, 50, "System partition (twln) cannot be read");
            sec_note(h, "Error %d. The console may be bricked or the NAND keys are wrong (non-DSi console?).",
                     n->main_rc);
        }
        else
        {
            sec_pass(h, "System partition mounts (%s)", dm_fs_name(n->main.type));
            if (n->main_fatdiff > 0)
                sec_warn(h, 10, "FAT copies differ in %ld {1?sector|sectors}", (long)n->main_fatdiff);
            else if (n->main_fatdiff == 0)
                sec_pass(h, "Both FAT copies are identical");
            if (n->main_usage_ok)
            {
                uint64_t fb = (uint64_t)n->main_usage.free_clusters * n->main.cluster_bytes;
                dm_fmt_size(a, sizeof(a), fb);
                if (fb < 1024 * 1024)
                    sec_warn(h, 10, "Only %s free on the system partition", a);
                else
                    sec_pass(h, "%s free (%lu blocks)", a, (unsigned long)(fb / (128 * 1024)));
                if (n->main_usage.bad_clusters)
                    sec_warn(h, 10, "%lu {1?cluster|clusters} marked bad", (unsigned long)n->main_usage.bad_clusters);
            }
            if (n->main_chk_ran)
            {
                sec_head(h, "System partition structure");
                dm_chk_report(&n->main_chk, h, true);
            }

            // System files
            sec_head(h, "Essential system files");
            int missing = 0, blank = 0, okc = 0;
            for (int i = 0; i < n->nsys; i++)
            {
                const dm_sysfile *f = &n->sys[i];
                if (!f->required)
                    continue;
                if (!f->present)
                {
                    missing++;
                    sec_fail(h, 40, "Missing: %s", f->path);
                }
                else if (f->blank)
                {
                    blank++;
                    sec_fail(h, 35, "Blank/erased: %s", f->path);
                }
                else
                    okc++;
            }
            if (!missing && !blank)
                sec_pass(h, "All %d essential files present", okc);
            if (n->hwinfo_ok)
                sec_pass(h, "HWINFO_S: region %s, launcher %08lX", dm_region_name(n->region),
                         (unsigned long)n->launcher_tid);
            if (n->sysver[0])
                sec_kv(h, ST_NONE, "System version", "%s", n->sysver);

            // Titles
            sec_head(h, "Installed titles");
            if (!n->launcher_found)
                sec_fail(h, 40, "System Menu (launcher) title not found");
            int sys_ok = 0, sys_bad = 0, user_ok = 0, user_bad = 0, unchecked = 0;
            for (int i = 0; i < n->ntitles; i++)
            {
                const dm_title *t = &n->titles[i];
                bool bad = false;
                const char *why = "";
                if (t->tmd_size == 0)
                {
                    bad = true;
                    why = "TMD missing";
                }
                else if (!t->tmd_ok)
                {
                    bad = true;
                    why = "TMD damaged";
                }
                else if (!t->content_present)
                {
                    bad = true;
                    why = "content missing";
                }
                else if (!t->size_ok)
                {
                    bad = true;
                    why = "size mismatch";
                }
                else if (t->read_error)
                {
                    bad = true;
                    why = "read error";
                }
                else if (t->hash_checked && !t->hash_ok)
                {
                    bad = true;
                    why = "SHA-1 mismatch";
                }
                else if (!t->hash_checked)
                    unchecked++;
                if (bad && t->is_system)
                {
                    sys_bad++;
                    if (sys_bad <= 6)
                        sec_fail(h, 15, "%s: %s", t->name, why);
                }
                else if (bad)
                {
                    user_bad++;
                    if (user_bad <= 6)
                        sec_warn(h, 4, "%s: %s", t->name, why);
                }
                else if (t->is_system)
                    sys_ok++;
                else
                    user_ok++;
            }
            if (sys_bad == 0 && n->n_system)
                sec_pass(h, "%d system titles OK%s", sys_ok, unchecked ? "" : " (SHA-1 verified)");
            if (n->n_dsiware)
                sec_kv(h, user_bad ? ST_WARN : ST_PASS, "DSiWare", "%d installed, %d OK, %d damaged", n->n_dsiware, user_ok,
                       user_bad);
            if (unchecked)
                sec_note(h, "%d {1?title|titles} checked by size only.", unchecked);

            sec_head(h, "Brick protection");
            if (n->unl.installed)
                sec_pass(h, "Unlaunch installed (%s)", n->unl.version);
            else if (n->launcher_found)
            {
                sec_info(h, "Unlaunch is not installed");
                sec_note(h, "Without Unlaunch a NAND problem can brick the console. Keep a NAND backup on your PC.");
            }
        }

        if (n->photo_rc != DM_FAT_OK)
            sec_warn(h, 10, "Photo partition (twlp) cannot be read");
        else
        {
            sec_pass(h, "Photo partition mounts (%lu photos)", (unsigned long)n->photo_count);
            if (n->photo_fatdiff > 0)
                sec_warn(h, 5, "Photo FAT copies differ (%ld sectors)", (long)n->photo_fatdiff);
            if (n->photo_chk_ran)
            {
                sec_head(h, "Photo partition structure");
                dm_chk_report(&n->photo_chk, h, false);
            }
        }
    }

    if (info)
    {
        dm_fmt_size(a, sizeof(a), (uint64_t)n->total_sectors * 512);
        sec_kv(info, ST_NONE, "eMMC size", "%s (%lu sectors)", a, (unsigned long)n->total_sectors);
        if (n->hwinfo_ok)
        {
            char ser[16];
            mask_serial(n->serial, ser, sizeof(ser), privacy);
            sec_kv(info, ST_NONE, "Region", "%s (%u, '%c')", dm_region_name(n->region), n->region,
                   n->region_letter >= 0x20 && n->region_letter < 0x7F ? n->region_letter : '?');
            sec_kv(info, ST_NONE, "Serial", "%s", ser);
            sec_kv(info, ST_NONE, "Launcher TID", "00030017-%08lX", (unsigned long)n->launcher_tid);
        }
        sec_kv(info, ST_NONE, "System version", "%s", n->sysver[0] ? n->sysver : "unknown");
        for (int i = 0; i < 4; i++)
        {
            const dm_mbr_part *p = &n->mbr.p[i];
            if (!p->type)
                continue;
            dm_fmt_size(b, sizeof(b), (uint64_t)p->sectors * 512);
            sec_kv(info, ST_NONE, i == 0 ? "Partition 0" : (i == 1 ? "Partition 1" : (i == 2 ? "Partition 2" : "Partition 3")),
                   "%02X @%06lX %s", p->type, (unsigned long)p->lba, b);
        }
        if (n->main_rc == DM_FAT_OK && n->main_usage_ok)
        {
            dm_fmt_size(a, sizeof(a), (uint64_t)n->main_usage.free_clusters * n->main.cluster_bytes);
            dm_fmt_size(b, sizeof(b), (uint64_t)n->main.num_clusters * n->main.cluster_bytes);
            sec_kv(info, ST_NONE, "twln free", "%s of %s", a, b);
        }
        if (n->photo_rc == DM_FAT_OK && n->photo_usage_ok)
        {
            dm_fmt_size(a, sizeof(a), (uint64_t)n->photo_usage.free_clusters * n->photo.cluster_bytes);
            dm_fmt_size(b, sizeof(b), (uint64_t)n->photo.num_clusters * n->photo.cluster_bytes);
            sec_kv(info, ST_NONE, "twlp free", "%s of %s", a, b);
        }
        sec_kv(info, ST_NONE, "Photos", "%lu", (unsigned long)n->photo_count);
        sec_kv(info, ST_NONE, "Unlaunch", "%s", n->unl.installed ? n->unl.version : "not installed");
        sec_kv(info, ST_NONE, "dev.kp", "%s", n->devkp_present ? (n->devkp_size ? "present (real)" : "present (empty)")
                                                               : "absent");
        if (n->sysmenu_log_size)
        {
            sec_kv(info, ST_NONE, "sysmenu.log", "%lu bytes, %lu lines", (unsigned long)n->sysmenu_log_size,
                   (unsigned long)n->sysmenu_log_lines);
            if (n->sysmenu_log_last[0])
                sec_note(info, "last: %s", n->sysmenu_log_last);
        }
        for (int i = 0; i < n->nsys; i++)
            sec_kv(info, ST_NONE, n->sys[i].path + 1, "%s%s", n->sys[i].present ? "present" : "missing",
                   n->sys[i].blank ? " (blank)" : "");
        sec_kv(info, ST_NONE, "Titles", "%d system, %d DSiWare", n->n_system, n->n_dsiware);
        for (int i = 0; i < n->ntitles; i++)
        {
            const dm_title *t = &n->titles[i];
            dm_fmt_size(a, sizeof(a), t->file_size);
            sec_note(info, "%08lX-%08lX v%u %s %s", (unsigned long)t->tid_high, (unsigned long)t->tid_low, t->version,
                     a, t->name);
        }
    }
}

bool dm_nand_identity(const dm_blockdev *bd, dm_nand_ident *id)
{
    memset(id, 0, sizeof(*id));
    if (!bd)
        return false;
    dm_fat *v = (dm_fat *)malloc(sizeof(dm_fat));
    uint8_t *buf = (uint8_t *)malloc(0x2000);
    dm_fat_dir *dir = (dm_fat_dir *)malloc(sizeof(dm_fat_dir));
    bool ok = false;
    if (!v || !buf || !dir)
        goto out;
    uint8_t s[512];
    dm_mbr mbr;
    uint32_t p0 = DM_DSI_P0_LBA, p0n = DM_DSI_P0_SIZE;
    if (dm_bd_read(bd, 0, 1, s) && dm_mbr_parse(s, &mbr) && mbr.p[0].type && mbr.p[0].sectors)
    {
        p0 = mbr.p[0].lba;
        p0n = mbr.p[0].sectors;
    }
    if (dm_fat_mount(v, bd, p0, p0n) != DM_FAT_OK)
        goto out;
    uint8_t hw[0xA4];
    uint32_t sz = 0;
    if (read_small(v, "/sys/HWINFO_S.dat", hw, sizeof(hw), &sz) && sz >= sizeof(hw))
    {
        id->hwinfo_ok = true;
        id->region = hw[0x90];
        memcpy(id->serial, hw + 0x91, 12);
        id->serial[12] = '\0';
        for (int i = 0; i < 12; i++)
            if (id->serial[i] && (id->serial[i] < 0x20 || id->serial[i] > 0x7E))
                id->serial[i] = '?';
        id->launcher_tid = dm_rd32le(hw + 0xA0);
    }
    // The settings are kept in two copies. 128h bytes from 88h on are what the
    // System Menu gives a program at 2000400h; the tests are the ones TWiLight
    // Menu++ makes there.
    static const char *const k_cfg[2] = { "/shared1/TWLCFG0.dat", "/shared1/TWLCFG1.dat" };
    for (int i = 0; i < 2 && !id->settings_ok; i++)
    {
        if (!read_small(v, k_cfg[i], buf, 0x200, &sz) || sz < 0x200)
            continue;
        const uint8_t *c = buf + 0x88;
        if (!c[0x00] || c[0x01] || c[0x02] || c[0x04] || !c[0x48] || c[0x06] > 7 || c[0x44] > 15)
            continue;
        id->settings_ok = true;
        id->language = c[0x06];
        id->color = c[0x44];
    }
    ok = true;
    dm_fat_dirent cat, e;
    if (!dm_fat_lookup(v, "/title/0003000f", &cat) || !(cat.attr & DM_ATTR_DIR))
        goto out;
    dm_fat_opendir(v, cat.cluster, dir);
    while (dm_fat_readdir(dir, &e) == 1)
    {
        if (!(e.attr & DM_ATTR_DIR) || !is_hex8(e.name))
            continue;
        uint32_t low = (uint32_t)strtoul(e.name, NULL, 16);
        if (!is_verdata(0x0003000F, low))
            continue;
        if (id->sysver[0] && !(id->hwinfo_ok && (low & 0xFF) == (id->launcher_tid & 0xFF)))
            continue;
        char path[64];
        snprintf(path, sizeof(path), "/title/0003000f/%08lx/content/title.tmd", (unsigned long)low);
        uint32_t tsz = 0;
        if (!read_small(v, path, buf, 0x2000, &tsz))
            continue;
        uint64_t tid, csize;
        uint16_t ver, ncont;
        uint32_t cid;
        uint8_t sha[20];
        if (!dm_tmd_parse(buf, DM_MIN(tsz, 0x2000u), &tid, &ver, &ncont, &cid, &csize, sha))
            continue;
        snprintf(path, sizeof(path), "/title/0003000f/%08lx/content/%08lx.app", (unsigned long)low,
                 (unsigned long)cid);
        dm_fat_dirent app;
        char sv[16];
        if (dm_fat_lookup(v, path, &app) && read_verdata(v, &app, buf, 0x2000, sv, sizeof(sv)))
            dm_strlcpy(id->sysver, sv, sizeof(id->sysver));
    }
out:
    free(dir);
    free(buf);
    free(v);
    return ok;
}
