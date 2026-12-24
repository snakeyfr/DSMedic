// DS Medic - the DSi's NAND: the system's own files.
//
// Which of them the DSi cannot do without, whether they are intact, as far as
// their own checksums and layouts can tell, and what the console says about
// itself in them: serial number, region, language and colour.
// SPDX-License-Identifier: MIT
#include "dsinand_parts.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "hash.h"

// Tried on the DSi's own menu: each of them missing, blank, and with a byte changed.
static const struct
{
    const char *path;
    dm_need need;
} k_files[] = {
    { "/sys/HWINFO_S.dat", DM_NEED_START },        // "Error: 1-2435-8325"
    { "/sys/HWINFO_N.dat", DM_NEED_START },        // "An error has occurred."
    { "/sys/TWLFontTable.dat", DM_NEED_PROGRAMS }, // the same, but only in System Settings and other programs
    { "/sys/cert.sys", DM_NEED_START },            // "Error: 1-2435-8325"
    { "/shared1/TWLCFG0.dat", DM_NEED_SETTINGS },  // with both of them gone, the first-time setup starts
    { "/shared1/TWLCFG1.dat", DM_NEED_SETTINGS },
    { "/sys/HWID.sgn", DM_NEED_NONE },             // for the DSi Shop
    { "/shared2/0000", DM_NEED_NONE },             // recordings of DSi Sound
};

static bool sha1_is(const uint8_t want[20], const uint8_t *data, size_t len)
{
    uint8_t got[20];
    dm_sha1_ctx c;
    dm_sha1_init(&c);
    dm_sha1_update(&c, data, len);
    dm_sha1_final(&c, got);
    return memcmp(got, want, sizeof(got)) == 0;
}

// ---------------------------------------------------------------------------
// what is in the files

typedef struct
{
    char serial[13];
    uint8_t region;
    uint32_t launcher_tid;
} hwinfo;

// HWINFO_S.dat: who this console is. The signature at its start depends on
// the console's secret ID, so only the layout is checked here.
static bool hwinfo_s_read(const uint8_t *f, uint32_t size, hwinfo *h)
{
    memset(h, 0, sizeof(*h));
    if (size < 0xA4 || dm_rd32le(f + 0x80) != 1 || dm_rd32le(f + 0x84) != 0x1C)
        return false;
    h->region = f[0x90];
    memcpy(h->serial, f + 0x91, 12);
    for (int i = 0; i < 12; i++)
        if (h->serial[i] && (h->serial[i] < 0x20 || h->serial[i] > 0x7E))
            h->serial[i] = '?';
    h->launcher_tid = dm_rd32le(f + 0xA0);
    return h->region <= 5 && (h->launcher_tid >> 8) == 0x484E41; // "HNA"
}

// HWINFO_N.dat: 14h bytes of IDs at 88h, their SHA-1 at the start.
static bool hwinfo_n_ok(const uint8_t *f, uint32_t size)
{
    return size >= 0x9C && sha1_is(f, f + 0x88, 0x14);
}

// TWLCFG0.dat and TWLCFG1.dat: the settings are 128h bytes at 88h, their
// SHA-1 is at the start.
bool dm_dsi_settings_ok(const uint8_t *f, uint32_t size)
{
    return size >= 0x1B0 && dm_rd32le(f + 0x84) == 0x128 && sha1_is(f, f + 0x88, 0x128);
}

// cert.sys: Nintendo's certificates, the same file on every retail DSi. It
// is A00h bytes long, or F40h once the DSi Shop was opened. These marks are
// in each of its sectors, so a sector that is lost gets noticed.
static bool certs_ok(const uint8_t *f, uint32_t size)
{
    static const struct
    {
        uint16_t at;
        uint32_t type;    // of the signature, 0 = none here
        const char *name; // who signed, or whose key it is
    } k_marks[] = {
        { 0x000, 0x00010001, NULL }, { 0x140, 0, "Root-CA00000001" }, { 0x184, 0, "XS00000006" },
        { 0x300, 0x00010000, NULL }, { 0x540, 0, "Root" },            { 0x584, 0, "CA00000001" },
        { 0x700, 0x00010001, NULL }, { 0x840, 0, "Root-CA00000001" }, { 0x884, 0, "CP00000007" },
        { 0xA00, 0x00010001, NULL }, { 0xB40, 0, "Root-CA00000001" }, { 0xB84, 0, "MS00000008" },
        { 0xC40, 0x00010001, NULL }, { 0xD80, 0, "Root-CA00000001" }, { 0xDC4, 0, "XS00000003" },
        { 0xF08, 0x00010001, NULL },
    };
    if (size != 0xA00 && size != 0xF40)
        return false;
    for (size_t i = 0; i < DM_ARRAY_LEN(k_marks) && k_marks[i].at < size; i++)
    {
        const uint8_t *p = f + k_marks[i].at;
        if (k_marks[i].name ? memcmp(p, k_marks[i].name, strlen(k_marks[i].name) + 1) != 0
                            : dm_rd32be(p) != k_marks[i].type)
            return false;
    }
    return true;
}

enum
{
    START_SIZE = 0x1000, // so much of a file is read to judge it: all of cert.sys, all that counts in the others
    BLOCK_SIZE = 32 * 1024,
    FONT_MAX = 16,
};

// TWLFontTable.dat: a list of fonts with a SHA-1 of the list, and one of each
// font. false = stopped by the user, or not enough memory.
static bool font_check(dm_nand *n, const dm_fat_dirent *e, const uint8_t *start, const dm_nand_opts *o, bool *good)
{
    *good = false;
    int fonts = start[0x84]; // 3, or 9 with six empty ones on a Chinese or Korean DSi
    if (e->size < START_SIZE || fonts < 1 || fonts > FONT_MAX || !sha1_is(start + 0x8C, start + 0xA0, fonts * 0x40u))
        return true;
    *good = true;
    if (!o || !o->verify_hashes)
        return true;
    uint8_t *buf = (uint8_t *)malloc(BLOCK_SIZE);
    n->no_memory = !buf;
    if (!buf)
        return false;
    bool go_on = true;
    for (int i = 0; i < fonts && *good && go_on; i++)
    {
        const uint8_t *font = start + 0xA0 + i * 0x40;
        uint32_t size = dm_rd32le(font + 0x20), at = dm_rd32le(font + 0x24);
        if (!size)
            continue;
        if (at > e->size || size > e->size - at)
        {
            *good = false;
            break;
        }
        uint8_t got[20];
        dm_sha1_ctx c;
        dm_sha1_init(&c);
        for (uint32_t done = 0; done < size && *good && go_on;)
        {
            uint32_t m = DM_MIN(size - done, (uint32_t)BLOCK_SIZE);
            if (dm_fat_read(&n->main, e, at + done, buf, m) != (int32_t)m)
                *good = false;
            dm_sha1_update(&c, buf, m);
            done += m;
            go_on = nand_progress(o, 20, "Checking system files");
        }
        dm_sha1_final(&c, got);
        if (memcmp(got, font + 0x2C, sizeof(got)) != 0)
            *good = false;
    }
    free(buf);
    return go_on;
}

// ---------------------------------------------------------------------------
// the check

static bool blank(const uint8_t *d, uint32_t len)
{
    bool z = true, ff = true;
    for (uint32_t i = 0; i < len; i++)
    {
        z &= d[i] == 0;
        ff &= d[i] == 0xFF;
    }
    return z || ff;
}

// What the System Menu wrote down about its starts and errors.
static void read_menu_log(dm_nand *n)
{
    dm_fat_dirent e;
    if (!dm_fat_lookup(&n->main, "/sys/log/sysmenu.log", &e) || (e.attr & DM_ATTR_DIR))
        return;
    n->sysmenu_log_size = e.size;
    uint32_t m = DM_MIN(e.size, 32768u);
    char *lb = (char *)malloc(m + 1);
    if (lb && dm_fat_read(&n->main, &e, 0, lb, m) == (int32_t)m)
    {
        lb[m] = '\0';
        char *line = lb;
        for (uint32_t k = 0; k <= m; k++)
        {
            if (lb[k] != '\n' && lb[k] != '\0')
                continue;
            bool last = lb[k] == '\0';
            lb[k] = '\0';
            size_t len = strlen(line);
            while (len && (line[len - 1] == '\r' || line[len - 1] == ' '))
                line[--len] = '\0';
            if (len)
            {
                n->sysmenu_log_lines++;
                size_t o = 0;
                for (size_t q = 0; q < len && o + 1 < sizeof(n->sysmenu_log_last); q++)
                    n->sysmenu_log_last[o++] = ((uint8_t)line[q] >= 0x20 && (uint8_t)line[q] < 0x7F) ? line[q] : '.';
                n->sysmenu_log_last[o] = '\0';
            }
            line = lb + k + 1;
            if (last)
                break;
        }
    }
    free(lb);
}

// The day on which the console passed its last test in the factory. The tests
// wrote down what they did, a line each:
//   0,FINAL,OK,1.5,09/02/13,10:42,...
// (a count, the test, how it went, the program's version, year/month/day, the
// time). The first FINAL that went well counts: some consoles were tested
// again much later. On a few the factory's clock was not set.
static void read_factory_log(dm_fat *v, char made[11])
{
    char log[1024];
    uint32_t size;
    made[0] = '\0';
    if (!nand_read_start(v, "/sys/log/product.log", (uint8_t *)log, sizeof(log) - 1, &size))
        return;
    log[DM_MIN(size, sizeof(log) - 1)] = '\0';
    const char *p = strstr(log, ",FINAL,OK,");
    p = p ? strchr(p + strlen(",FINAL,OK,"), ',') : NULL; // behind the program's version
    unsigned year, month, day;
    if (!p || sscanf(p, ",%2u/%2u/%2u", &year, &month, &day) != 3)
        return;
    if (year >= 8 && year <= 15 && month >= 1 && month <= 12 && day >= 1 && day <= 31)
        snprintf(made, 11, "20%02u-%02u-%02u", year, month, day);
}

bool nand_check_files(dm_nand *n, const dm_nand_opts *o)
{
    uint8_t *buf = (uint8_t *)malloc(START_SIZE);
    n->no_memory = !buf;
    if (!buf)
        return false;
    bool go_on = true;
    for (size_t i = 0; i < DM_ARRAY_LEN(k_files) && go_on; i++)
    {
        dm_sysfile *f = &n->sys[n->nsys++];
        memset(f, 0, sizeof(*f));
        f->path = k_files[i].path;
        f->need = k_files[i].need;
        f->state = DM_FILE_MISSING;
        dm_fat_dirent e;
        if (!dm_fat_lookup(&n->main, f->path, &e) || (e.attr & DM_ATTR_DIR))
            continue;
        f->size = e.size;
        uint32_t m = DM_MIN(e.size, (uint32_t)START_SIZE);
        memset(buf, 0, START_SIZE);
        bool good = dm_fat_read(&n->main, &e, 0, buf, m) == (int32_t)m;
        if (good && blank(buf, DM_MIN(m, 512u)))
        {
            f->state = DM_FILE_BLANK;
            continue;
        }
        const char *name = strrchr(f->path, '/') + 1;
        if (!strcmp(name, "HWINFO_S.dat"))
        {
            hwinfo h;
            good = good && hwinfo_s_read(buf, e.size, &h);
            if (good)
            {
                n->hwinfo_ok = true;
                n->region = h.region;
                memcpy(n->serial, h.serial, sizeof(n->serial));
                n->launcher_tid = h.launcher_tid;
                n->region_letter = (char)(h.launcher_tid & 0xFF);
            }
        }
        else if (!strcmp(name, "HWINFO_N.dat"))
            good = good && hwinfo_n_ok(buf, e.size);
        else if (!strcmp(name, "cert.sys"))
            good = good && certs_ok(buf, e.size);
        else if (!strcmp(name, "TWLFontTable.dat"))
        {
            bool font = false;
            go_on = !good || font_check(n, &e, buf, o, &font);
            good = good && font;
        }
        else if (f->need == DM_NEED_SETTINGS)
            good = good && dm_dsi_settings_ok(buf, e.size);
        f->state = good ? DM_FILE_GOOD : DM_FILE_DAMAGED;
    }
    free(buf);
    dm_fat_dirent e;
    if (dm_fat_lookup(&n->main, "/sys/dev.kp", &e))
    {
        n->devkp_present = true;
        n->devkp_size = e.size;
    }
    read_menu_log(n);
    read_factory_log(&n->main, n->made);
    return go_on;
}

// ---------------------------------------------------------------------------
// the quick look at who this console is

// Language and favourite colour, from the settings file that the DSi uses:
// the good one, or of two good ones the one it wrote last. A counter from 0
// to 7Fh in them tells which that is.
static void read_settings(dm_fat *v, dm_nand_ident *id)
{
    uint8_t f[2][0x200];
    bool good[2];
    for (int i = 0; i < 2; i++)
    {
        uint32_t size = 0;
        good[i] = nand_read_start(v, i ? "/shared1/TWLCFG1.dat" : "/shared1/TWLCFG0.dat", f[i], sizeof(f[i]), &size) &&
                  size >= sizeof(f[i]) && dm_dsi_settings_ok(f[i], size);
    }
    if (!good[0] && !good[1])
        return;
    int ahead = (f[1][0x81] - f[0][0x81]) & 0x7F; // the second file was saved so many times more often
    int use = good[0] && good[1] ? ahead > 0 && ahead < 0x40 : good[1];
    // The System Menu gives a program the 128h bytes from 88h on, at 2000400h;
    // the tests are the ones that TWiLight Menu++ makes there.
    const uint8_t *c = f[use] + 0x88;
    if (!c[0x00] || c[0x01] || c[0x02] || c[0x04] || !c[0x48] || c[0x06] > 7 || c[0x44] > 15)
        return;
    id->settings_ok = true;
    id->language = c[0x06];
    id->color = c[0x44];
}

bool dm_nand_identity(const dm_blockdev *bd, dm_nand_ident *id)
{
    memset(id, 0, sizeof(*id));
    dm_fat *v = bd ? (dm_fat *)malloc(sizeof(dm_fat)) : NULL;
    if (!v)
        return false;
    uint8_t s[512];
    dm_mbr mbr;
    uint32_t p0 = DM_DSI_P0_LBA, p0n = DM_DSI_P0_SIZE;
    if (dm_bd_read(bd, 0, 1, s) && dm_mbr_parse(s, &mbr) && mbr.p[0].type && mbr.p[0].sectors)
    {
        p0 = mbr.p[0].lba;
        p0n = mbr.p[0].sectors;
    }
    bool ok = dm_fat_mount(v, bd, p0, p0n) == DM_FAT_OK;
    if (ok)
    {
        uint32_t size = 0;
        hwinfo h;
        if (nand_read_start(v, "/sys/HWINFO_S.dat", s, 0xA4, &size) && size >= 0xA4 && hwinfo_s_read(s, size, &h))
        {
            id->hwinfo_ok = true;
            id->region = h.region;
            memcpy(id->serial, h.serial, sizeof(id->serial));
            id->launcher_tid = h.launcher_tid;
        }
        read_settings(v, id);
        read_factory_log(v, id->made);
        nand_system_version(v, id->launcher_tid, id->sysver, sizeof(id->sysver));
    }
    free(v);
    return ok;
}
