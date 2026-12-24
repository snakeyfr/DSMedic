// DS Medic - the DSi's NAND: the installed titles.
//
// A title is a program or a data file in /title/<kind>/<id>. Its title.tmd
// says how big the content file is and which SHA-1 it has. /ticket holds the
// permission to start it. The Version Data title knows the System Menu's
// version. The Unlaunch jailbreak lives in a title.tmd of the System Menu.
// SPDX-License-Identifier: MIT
#include "dsinand_parts.h"
#include "lang.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "hash.h"

enum
{
    KIND_DSIWARE = 0x00030004,
    KIND_PROGRAM = 0x00030005, // camera, sound, PictoChat...
    KIND_DATA = 0x0003000F,    // not programs: Wi-Fi firmware, version data...
    KIND_TOOL = 0x00030015,    // System Settings, DSi Shop
    KIND_MENU = 0x00030017,

    BACKUP_LAUNCHER = 0x484E4141, // "HNAA": what the DSi starts when its own System Menu is missing or damaged
    LAUNCHER_142 = 0x0400,        // the launcher's version in System Menu 1.4.2 (China and Korea: 1.4.3)
};

// The titles that come with every DSi, by the first three letters of their
// code (the fourth is the region). Tried on the DSi's own menu: what it does
// when the folder of one of them is gone. Nintendo Zone and the browser are
// not on every DSi, and nobody misses the cartridge whitelist.
static const struct
{
    uint32_t kind;
    char code[4];
    const char *name;
    dm_need need;
} k_known[] = {
    { KIND_MENU, "HNA", "System Menu", DM_NEED_START },
    { KIND_DATA, "HNC", "Wi-Fi Firmware", DM_NEED_START },
    { KIND_DATA, "HNL", "Version Data", DM_NEED_START },
    { KIND_PROGRAM, "HNI", "DSi Camera", DM_NEED_START },
    { KIND_TOOL, "HNB", "System Settings", DM_NEED_PROGRAMS },
    { KIND_TOOL, "HNF", "DSi Shop", DM_NEED_NONE },
    { KIND_PROGRAM, "HND", "DS Download Play", DM_NEED_NONE },
    { KIND_PROGRAM, "HNE", "PictoChat", DM_NEED_NONE },
    { KIND_PROGRAM, "HNK", "DSi Sound", DM_NEED_NONE },
    // from here on: not on every DSi
    { KIND_DATA, "HNH", "DS Cart Whitelist", DM_NEED_NONE },
    { KIND_PROGRAM, "HNJ", "Nintendo Zone", DM_NEED_NONE },
    { KIND_DSIWARE, "HNG", "DSi Browser", DM_NEED_NONE },
};
enum
{
    BUILTINS = 9
};

const char *dm_nand_builtin(int i, dm_need *need)
{
    if (i < 0 || i >= BUILTINS)
        return NULL;
    *need = k_known[i].need;
    return k_known[i].name;
}

static bool has_code(uint32_t tid_low, const char *code)
{
    return (uint8_t)(tid_low >> 24) == (uint8_t)code[0] && (uint8_t)(tid_low >> 16) == (uint8_t)code[1] &&
           (uint8_t)(tid_low >> 8) == (uint8_t)code[2];
}

const char *dm_title_name(uint32_t tid_high, uint32_t tid_low, char *buf, size_t len)
{
    char code[5];
    for (int i = 0; i < 4; i++)
    {
        uint8_t ch = (uint8_t)(tid_low >> (24 - i * 8));
        code[i] = (ch >= 0x20 && ch < 0x7F) ? (char)ch : '?';
    }
    code[4] = '\0';
    for (size_t i = 0; i < DM_ARRAY_LEN(k_known); i++)
    {
        if (has_code(tid_low, k_known[i].code))
        {
            phrase(buf, len, "%s (%c)", k_known[i].name, code[3]);
            return buf;
        }
    }
    if (tid_high == KIND_DSIWARE)
        phrase(buf, len, "DSiWare %s", code);
    else
        phrase(buf, len, "Title %s", code);
    return buf;
}

const char *dm_title_problem(const dm_title *t, bool *half)
{
    bool h = true;
    const char *why = NULL;
    if (t->in_tmd || (t->backup && !t->tmd_ok))
        return NULL; // Unlaunch's own folder, or what is left of it
    if (t->tmd_size == 0)
        why = "TMD missing";
    else if (!t->tmd_ok)
        why = t->marked ? "TMD changed for Unlaunch, which is gone" : "TMD damaged";
    else if (!t->content_present)
        why = "content missing";
    else
    {
        h = false;
        if (!t->size_ok)
            why = "size mismatch";
        else if (t->read_error)
            why = "read error";
        else if (t->hash_checked && !t->hash_ok)
            why = "SHA-1 mismatch";
    }
    if (half)
        *half = h && why;
    return why;
}

// ---------------------------------------------------------------------------
// title.tmd

enum
{
    TMD_SIZE = 0x208,
    NDS_HEADER = 0x160, // the part of a program's header that is used here
};

bool dm_tmd_parse(const uint8_t *f, uint32_t size, dm_tmd *t)
{
    memset(t, 0, sizeof(*t));
    if (size < TMD_SIZE)
        return false;
    uint32_t type = dm_rd32be(f);
    // Nintendo's have an RSA-2048 signature. The ones that homebrew tools make (maketmd.c in NAND Title Manager) have
    // nothing there, and no name of who signed it either.
    if (type != 0x00010001 && (type != 0 || f[0x140]))
        return false;
    t->has_signature = type != 0;
    t->tid_high = dm_rd32be(f + 0x18C);
    t->tid_low = dm_rd32be(f + 0x190);
    t->version = dm_rd16be(f + 0x1DC);
    t->num_contents = dm_rd16be(f + 0x1DE);
    t->content_id = dm_rd32be(f + 0x1E4);
    t->content_size = dm_rd64be(f + 0x1EC);
    memcpy(t->sha1, f + 0x1F4, 20);
    return t->num_contents >= 1;
}

bool dm_tmd_program(const uint8_t *f, uint32_t size, bool *unlaunch, char version[8])
{
    // The checksum of the header in each UNLAUNCH.DSI on https://problemkaputt.de/unlaunch.htm.
    static const struct
    {
        uint16_t crc;
        char version[4];
    } k_unlaunch[] = {
        { 0x209B, "0.8" }, { 0x5B08, "0.9" }, { 0x93DD, "1.0" }, { 0x1F98, "1.1" }, { 0xEAC4, "1.2" },
        { 0x098F, "1.3" }, { 0x7E17, "1.4" }, { 0xBD72, "1.5" }, { 0xFA8B, "1.6" }, { 0xD8AC, "1.7" },
        { 0x5065, "1.8" }, { 0x5330, "1.9" }, { 0x299E, "2.0" },
    };
    const uint8_t *h = f + TMD_SIZE;
    *unlaunch = false;
    version[0] = '\0';
    if (size < TMD_SIZE + NDS_HEADER || dm_crc16(0xFFFF, h, 0x15E) != dm_rd16le(h + 0x15E))
        return false;
    *unlaunch = memcmp(h, "UNLAUNCH.DSI", 12) == 0; // the program's name
    for (size_t i = 0; *unlaunch && i < DM_ARRAY_LEN(k_unlaunch); i++)
        if (k_unlaunch[i].crc == dm_rd16le(h + 0x15E))
            dm_strlcpy(version, k_unlaunch[i].version, 8);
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
    if (fat_size < 12 + nfiles * 8 || fat_size > size || hs + fat_size + 8 > size)
        return false;
    // BTNF: file name table
    const uint8_t *fnt = fat + fat_size;
    if (memcmp(fnt, "BTNF", 4) != 0)
        return false;
    uint32_t fnt_size = dm_rd32le(fnt + 4);
    if (fnt_size < 16 || fnt_size > size || (uint32_t)(fnt - d) + fnt_size + 8 > size)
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
            if (b < a || b > size - data0)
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

// ---------------------------------------------------------------------------
// the System Menu's version, from the Version Data title

static bool is_verdata(uint32_t high, uint32_t low)
{
    return high == KIND_DATA && has_code(low, "HNL");
}

// The title of the console's own region goes before one of another region.
static bool better_verdata(uint32_t low, uint32_t launcher_tid, const char *found)
{
    return !found[0] || (launcher_tid && (low & 0xFF) == (launcher_tid & 0xFF));
}

static void read_verdata(dm_fat *v, const dm_fat_dirent *app, uint8_t *buf, uint32_t cap, char *out, size_t len)
{
    char ver[16];
    uint32_t want = DM_MIN(app->size, cap);
    if (want >= 0x90 && dm_fat_read(v, app, 0, buf, want) == (int32_t)want &&
        dm_verdata_parse(buf, want, ver, sizeof(ver), NULL, NULL))
        dm_strlcpy(out, ver, len);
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

void nand_system_version(dm_fat *v, uint32_t launcher_tid, char *out, size_t len)
{
    enum
    {
        CAP = 0x2000
    };
    out[0] = '\0';
    dm_fat_dirent kind, e;
    uint8_t *buf = (uint8_t *)malloc(CAP);
    dm_fat_dir *dir = (dm_fat_dir *)malloc(sizeof(dm_fat_dir));
    if (!buf || !dir || !dm_fat_lookup(v, "/title/0003000f", &kind) || !(kind.attr & DM_ATTR_DIR))
        goto out;
    dm_fat_opendir(v, kind.cluster, dir);
    while (dm_fat_readdir(dir, &e) == 1)
    {
        if (!(e.attr & DM_ATTR_DIR) || !is_hex8(e.name))
            continue;
        uint32_t low = (uint32_t)strtoul(e.name, NULL, 16);
        if (!is_verdata(KIND_DATA, low) || !better_verdata(low, launcher_tid, out))
            continue;
        char path[64];
        snprintf(path, sizeof(path), "/title/0003000f/%08lx/content/title.tmd", (unsigned long)low);
        uint32_t size = 0;
        dm_tmd tmd;
        if (!nand_read_start(v, path, buf, CAP, &size) || !dm_tmd_parse(buf, DM_MIN(size, (uint32_t)CAP), &tmd))
            continue;
        snprintf(path, sizeof(path), "/title/0003000f/%08lx/content/%08lx.app", (unsigned long)low,
                 (unsigned long)tmd.content_id);
        dm_fat_dirent app;
        if (dm_fat_lookup(v, path, &app))
            read_verdata(v, &app, buf, CAP, out, len);
    }
out:
    free(dir);
    free(buf);
}

// ---------------------------------------------------------------------------
// the check

enum
{
    BUF_SIZE = 64 * 1024
};

// The DSi's own menu starts no program without its ticket. (It starts itself
// without one, and the data titles are never started.)
static bool ticket_missing(dm_fat *v, const dm_title *t)
{
    if (t->tid_high != KIND_DSIWARE && t->tid_high != KIND_PROGRAM && t->tid_high != KIND_TOOL)
        return false;
    char path[48];
    dm_fat_dirent e;
    snprintf(path, sizeof(path), "/ticket/%08lx/%08lx.tik", (unsigned long)t->tid_high, (unsigned long)t->tid_low);
    if (dm_fat_lookup(v, path, &e))
        return e.size == 0;
    // one file can hold several tickets
    snprintf(path, sizeof(path), "/ticket/%08lx/00000000.tik", (unsigned long)t->tid_high);
    return !dm_fat_lookup(v, path, &e);
}

// Is this one of the titles that came with this console? Those have Nintendo's signature. (A homebrew tool can also put
// the same title of another region on the NAND.)
static bool came_with_it(const dm_nand *n, const dm_title *t)
{
    char region = (char)(t->tid_low & 0xFF);
    for (int i = 0; i < BUILTINS; i++)
        if (t->tid_high == k_known[i].kind && has_code(t->tid_low, k_known[i].code))
            return region == 'A' || !n->region_letter || region == n->region_letter;
    return false;
}

// Looks for Unlaunch in a title.tmd of the System Menu (tmd = its first got bytes).
//   - The first installer appends it to the title.tmd of the console's own
//     System Menu.
//   - The newer one puts it into the title.tmd of the backup launcher, behind
//     520 empty bytes, and makes the DSi start that one by changing the first
//     letter of the title ID in the other title.tmd from H to G. When it is
//     uninstalled, the letter is put back, and the backup can stay.
//   - A development console has only the backup launcher; there it goes into
//     that title.tmd too.
static void look_for_unlaunch(dm_nand *n, dm_title *t, const uint8_t *tmd, uint32_t got, bool read_only)
{
    bool unlaunch;
    char version[8];
    if (!dm_tmd_program(tmd, got, &unlaunch, version))
        return;
    bool empty = true;
    for (int i = 0; i < TMD_SIZE; i++)
        empty = empty && tmd[i] == 0;
    t->in_tmd = empty;
    if (!unlaunch || (t->backup && n->unl.installed))
        return;
    n->unl.installed = !t->backup;
    n->unl.kept = t->backup; // until it is known what the System Menu's own title.tmd says
    n->unl.unprotected = !read_only;
    dm_strlcpy(n->unl.version, version, sizeof(n->unl.version));
}

// After all titles: which of the two launchers does the DSi start?
static void which_launcher(dm_nand *n)
{
    dm_title *own = n->launcher >= 0 ? &n->titles[n->launcher] : NULL;
    bool backup = n->backup >= 0 && n->titles[n->backup].in_tmd;
    if (n->unl.kept && (!own || !own->tmd_ok || own->marked))
    {
        n->unl.kept = false;
        n->unl.installed = true;
    }
    if (own && own->marked && !backup)
        own->tmd_ok = false;
    // arm9/src/main.cpp of the newer installer says so, and it is true for every folder of that name, also an empty one.
    n->backup_stops_menu = n->backup >= 0 && own && own->tmd_ok && own->version == LAUNCHER_142;
}

// pct, what: the progress to show, as a large title takes a while.
// false = stopped by the user.
static bool check_title(dm_nand *n, dm_title *t, const dm_nand_opts *o, uint8_t *buf, int pct, const char *what)
{
    char dir[48], path[96];
    snprintf(dir, sizeof(dir), "/title/%08lx/%08lx", (unsigned long)t->tid_high, (unsigned long)t->tid_low);
    snprintf(path, sizeof(path), "%s/content/title.tmd", dir);
    if (!nand_read_start(&n->main, path, buf, TMD_SIZE + NDS_HEADER, &t->tmd_size))
        return true;
    uint32_t got_tmd = DM_MIN(t->tmd_size, (uint32_t)(TMD_SIZE + NDS_HEADER));
    dm_fat_dirent c;
    if (t->tid_high == KIND_MENU && has_code(t->tid_low, "HNA") && dm_fat_lookup(&n->main, path, &c))
        look_for_unlaunch(n, t, buf, got_tmd, c.attr & DM_ATTR_RO);
    dm_tmd tmd;
    if (!dm_tmd_parse(buf, got_tmd, &tmd) || (!tmd.has_signature && came_with_it(n, t)))
        return true;
    t->homebrew = !tmd.has_signature;
    t->ticket_missing = !t->homebrew && ticket_missing(&n->main, t);
    t->version = tmd.version;
    t->num_contents = tmd.num_contents;
    t->content_size = tmd.content_size;
    t->marked = t->tid_high == KIND_MENU && tmd.tid_low == (t->tid_low ^ ('H' << 24) ^ ('G' << 24));
    t->tmd_ok = tmd.tid_high == t->tid_high && (tmd.tid_low == t->tid_low || t->marked);
    snprintf(path, sizeof(path), "%s/content/%08lx.app", dir, (unsigned long)tmd.content_id);
    if (!dm_fat_lookup(&n->main, path, &c))
        return true;
    t->content_present = true;
    t->file_size = c.size;
    t->size_ok = (uint64_t)c.size == t->content_size;
    if (is_verdata(t->tid_high, t->tid_low) && better_verdata(t->tid_low, n->launcher_tid, n->sysver))
        read_verdata(&n->main, &c, buf, BUF_SIZE, n->sysver, sizeof(n->sysver));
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
        if (total && !nand_progress(o, pct, what))
            return false;
        int32_t r = dm_fat_fread(&f, buf, BUF_SIZE);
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
    t->hash_ok = memcmp(got, tmd.sha1, 20) == 0;
    return true;
}

// Finds the console's own System Menu, which HWINFO_S.dat names, and the backup launcher's folder. A DSi in the shops
// did not have that one.
static void find_launcher(dm_nand *n)
{
    n->launcher = n->backup = -1;
    for (int i = 0; i < n->ntitles; i++)
    {
        const dm_title *t = &n->titles[i];
        if (t->tid_high != KIND_MENU || !has_code(t->tid_low, "HNA"))
            continue;
        if (n->hwinfo_ok ? t->tid_low == n->launcher_tid : t->tid_low != BACKUP_LAUNCHER)
            n->launcher = i;
        else if (t->tid_low == BACKUP_LAUNCHER)
            n->backup = i;
    }
    if (n->backup >= 0 && !n->hwinfo_ok && n->launcher < 0)
    {
        n->launcher = n->backup; // a development console
        n->backup = -1;
    }
    else if (n->backup >= 0)
    {
        dm_title *t = &n->titles[n->backup];
        t->backup = true;
        n->n_system--;
        phrase(t->name, sizeof(t->name), "Backup launcher (HNAA)");
    }
}

// Which titles there are. false: too little memory to look.
static bool list_titles(dm_nand *n)
{
    dm_fat_dirent root, ke, te;
    dm_fat_dir *kinds = (dm_fat_dir *)malloc(sizeof(dm_fat_dir));
    dm_fat_dir *ids = (dm_fat_dir *)malloc(sizeof(dm_fat_dir));
    if (!kinds || !ids)
    {
        free(kinds);
        free(ids);
        return false;
    }
    if (dm_fat_lookup(&n->main, "/title", &root) && (root.attr & DM_ATTR_DIR))
    {
        dm_fat_opendir(&n->main, root.cluster, kinds);
        while (dm_fat_readdir(kinds, &ke) == 1)
        {
            if (!(ke.attr & DM_ATTR_DIR) || !is_hex8(ke.name))
                continue;
            uint32_t high = (uint32_t)strtoul(ke.name, NULL, 16);
            dm_fat_opendir(&n->main, ke.cluster, ids);
            while (dm_fat_readdir(ids, &te) == 1)
            {
                if (!(te.attr & DM_ATTR_DIR) || !is_hex8(te.name) || n->ntitles >= DM_NAND_MAX_TITLES)
                    continue;
                dm_title *t = &n->titles[n->ntitles++];
                memset(t, 0, sizeof(*t));
                t->tid_high = high;
                t->tid_low = (uint32_t)strtoul(te.name, NULL, 16);
                t->is_system = high != KIND_DSIWARE;
                dm_title_name(t->tid_high, t->tid_low, t->name, sizeof(t->name));
                if (t->is_system)
                    n->n_system++;
                else
                    n->n_dsiware++;
            }
        }
    }
    free(kinds);
    free(ids);
    find_launcher(n);
    for (int i = 0; i < BUILTINS; i++)
    {
        bool there = false;
        for (int k = 0; k < n->ntitles && !there; k++)
            there = n->titles[k].tid_high == k_known[i].kind && has_code(n->titles[k].tid_low, k_known[i].code);
        if (i == 0)
            there = n->launcher >= 0;
        if (!there)
            n->gone |= 1u << i;
    }
    return true;
}

// The titles that a stopped check did not get to are not damaged: it ends with false.
bool nand_check_titles(dm_nand *n, const dm_nand_opts *o)
{
    uint8_t *buf = (uint8_t *)malloc(BUF_SIZE);
    n->no_memory = !buf || !list_titles(n);
    bool go_on = !n->no_memory;
    // what came with the console first
    for (int pass = 0; pass < 2; pass++)
    {
        for (int i = 0; i < n->ntitles && go_on; i++)
        {
            dm_title *t = &n->titles[i];
            if (t->is_system != (pass == 0))
                continue;
            char what[48];
            phrase(what, sizeof(what), "Verifying %s", t->name);
            int pct = 40 + i * 50 / n->ntitles;
            go_on = nand_progress(o, pct, what) && check_title(n, t, o, buf, pct, what);
        }
    }
    if (go_on)
        which_launcher(n);
    free(buf);
    return go_on;
}
