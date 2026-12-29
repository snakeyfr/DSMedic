// DS Medic - ROM headers, DLDI info and setup checks.
// SPDX-License-Identifier: MIT
#include "carts.h"
#include "lang.h"

#include <stdio.h>

#include "hash.h"
#include "nandbackup.h"

static void ascii_field(char *dst, const uint8_t *src, size_t n)
{
    size_t o = 0;
    for (size_t i = 0; i < n; i++)
    {
        uint8_t c = src[i];
        if (c == 0)
            break;
        dst[o++] = (c >= 0x20 && c < 0x7F) ? (char)c : '?';
    }
    while (o && dst[o - 1] == ' ')
        o--;
    dst[o] = '\0';
}

const char *dm_unitcode_name(uint8_t u)
{
    switch (u)
    {
        case 0x00:
            return "DS";
        case 0x02:
            return "DS + DSi enhanced";
        case 0x03:
            return "DSi only";
        default:
            return N_("unknown");
    }
}

bool dm_nds_header_parse(const uint8_t *h, uint32_t len, dm_nds_header *o)
{
    memset(o, 0, sizeof(*o));
    if (len < 0x160)
        return false;
    ascii_field(o->title, h, 12);
    ascii_field(o->gamecode, h + 12, 4);
    ascii_field(o->maker, h + 16, 2);
    o->unitcode = h[0x12];
    o->capacity = h[0x14];
    o->region = h[0x1D];
    o->version = h[0x1E];
    o->arm9_size = dm_rd32le(h + 0x2C);
    o->arm7_size = dm_rd32le(h + 0x3C);
    o->rom_size = dm_rd32le(h + 0x80);
    o->logo_crc = dm_rd16le(h + 0x15C);
    o->logo_crc_ok = o->logo_crc == 0xCF56;
    o->hdr_crc_stored = dm_rd16le(h + 0x15E);
    o->hdr_crc_calc = dm_crc16(0xFFFF, h, 0x15E);
    o->hdr_crc_ok = o->hdr_crc_stored == o->hdr_crc_calc;
    o->homebrew = h[16] == 0 && h[17] == 0;
    o->valid = o->hdr_crc_ok && o->arm9_size > 0;
    return o->valid;
}

bool dm_gba_header_parse(const uint8_t *h, dm_gba_header *o)
{
    memset(o, 0, sizeof(*o));
    o->fixed_ok = h[0xB2] == 0x96;
    uint8_t sum = 0;
    for (int i = 0xA0; i <= 0xBC; i++)
        sum = (uint8_t)(sum + h[i]);
    o->checksum_calc = (uint8_t)(-(sum + 0x19));
    o->checksum_stored = h[0xBD];
    o->checksum_ok = o->checksum_calc == o->checksum_stored;
    o->present = o->fixed_ok;
    ascii_field(o->title, h + 0xA0, 12);
    ascii_field(o->gamecode, h + 0xAC, 4);
    ascii_field(o->maker, h + 0xB0, 2);
    o->version = h[0xBC];
    return o->present;
}

bool dm_dldi_patched(const dm_dldi_info *d)
{
    // the empty one calls itself "Default (No interface)", type "DLDI", and can neither read nor write
    return d->present && d->features && memcmp(d->io_type, "DLDI", 4) != 0;
}

void dm_dldi_describe(const dm_dldi_info *d, dm_section *s)
{
    if (!dm_dldi_patched(d))
    {
        sec_kv(s, ST_NONE, "DLDI driver", "none (not needed here)");
        return;
    }
    sec_kv(s, ST_NONE, "DLDI driver", "%s", d->name);
    sec_kv(s, ST_NONE, "DLDI type", "'%s' v%u", d->io_type, d->version);
    sec_kv(s, ST_NONE, "DLDI size", "%u bytes (slot %u bytes)", 1u << DM_MIN(d->driver_size_log2, 20),
           1u << DM_MIN(d->alloc_size_log2, 20));
    sec_kv(s, ST_NONE, "DLDI features", "%s%s%s%s%s", (d->features & 1) ? "read " : "", (d->features & 2) ? "write " : "",
           (d->features & 0x10) ? "slot-2 " : "", (d->features & 0x20) ? "slot-1 " : "",
           (d->features & 0x100) ? "ARM7" : "");
}

// --- setup checks ----------------------------------------------------------

static bool fs_exists(const dm_vfs *fs, const char *p, uint32_t *size, bool *dir)
{
    uint32_t sz = 0;
    bool d = false;
    bool ok = fs->stat(fs->ctx, p, &sz, &d);
    if (size)
        *size = sz;
    if (dir)
        *dir = d;
    return ok;
}

// Checks that an .nds file exists and its header CRC is intact.
static int check_nds(const dm_vfs *fs, dm_section *s, const char *path, const char *what, bool required)
{
    uint32_t size;
    bool dir;
    if (!fs_exists(fs, path, &size, &dir) || dir)
    {
        if (required)
            sec_fail(s, "%s missing (%s)", what, path);
        else
            sec_kv(s, ST_NONE, what, "not found");
        return 0;
    }
    uint8_t h[0x200];
    dm_nds_header nh;
    if (size < 0x200 || fs->read(fs->ctx, path, 0, h, sizeof(h)) != (int32_t)sizeof(h) ||
        !dm_nds_header_parse(h, sizeof(h), &nh))
    {
        sec_fail(s, "%s is damaged (bad header)", what);
        return -1;
    }
    char sz[24];
    dm_fmt_size(sz, sizeof(sz), size);
    if (size < nh.arm9_size)
    {
        sec_fail(s, "%s is truncated (%s)", what, sz);
        return -1;
    }
    sec_pass(s, "%s OK (%s, header CRC %04X)", what, sz, nh.hdr_crc_stored);
    return 1;
}

// unless: what to say when the file is not there, NULL when it has to be.
static void check_file(const dm_vfs *fs, dm_section *s, const char *path, const char *what, const char *unless,
                       uint32_t min_size)
{
    uint32_t size;
    bool dir;
    if (!fs_exists(fs, path, &size, &dir) || dir)
    {
        if (unless)
            sec_kv(s, ST_NONE, what, "%s", unless);
        else
            sec_fail(s, "%s missing (%s)", what, path);
        return;
    }
    if (size < min_size)
        sec_fail(s, "%s looks truncated (%lu bytes)", what, (unsigned long)size);
    else
        sec_pass(s, "%s present (%lu bytes)", what, (unsigned long)size);
}

static bool check_twlm(const dm_vfs *fs, dm_section *s)
{
    bool dir;
    if (!fs_exists(fs, "/_nds/TWiLightMenu", NULL, &dir) || !dir)
        return false;
    check_nds(fs, s, "/_nds/TWiLightMenu/main.srldr", "TWiLight main menu", true);
    check_file(fs, s, "/_nds/TWiLightMenu/settings.ini", "TWiLight settings", N_("made at its first start"), 1);
    return true;
}

void dm_twlm_on_flashcart(const dm_vfs *fs, dm_section *s)
{
    bool dir;
    if (!fs_exists(fs, "/_nds/TWiLightMenu", NULL, &dir) || !dir)
        return;
    sec_head(s, "TWiLight Menu++");
    check_twlm(fs, s);
}

// The name of a program: the first line of the English title in its banner. Empty when it has none.
// https://problemkaputt.de/gbatek.htm#dscartridgeicontitle
static void nds_title(const dm_vfs *fs, const char *path, char *out, size_t len)
{
    uint8_t at[4], version[2], t[2 * 48];
    size_t n = 0;
    if (fs->read(fs->ctx, path, 0x68, at, sizeof(at)) == (int32_t)sizeof(at) && dm_rd32le(at) &&
        fs->read(fs->ctx, path, dm_rd32le(at), version, 2) == 2 && version[0] >= 1 && version[0] <= 3 &&
        fs->read(fs->ctx, path, dm_rd32le(at) + 0x340, t, sizeof(t)) == (int32_t)sizeof(t))
        for (size_t i = 0; i < sizeof(t) && n + 1 < len; i += 2)
        {
            uint16_t c = dm_rd16le(t + i);
            if (!c || c == '\n')
                break;
            out[n++] = c >= 0x20 && c < 0x7F ? (char)c : '?';
        }
    out[n] = 0;
}

static bool fs_hidden(const dm_vfs *fs, const char *path)
{
    return fs->hidden && fs->hidden(fs->ctx, path);
}

// The menu of a DSpico. Its bootloader always starts /_picoboot.nds, which can also be another menu than Pico Launcher:
//   https://github.com/LNH-team/dspico-bootloader (arm9/source/main.cpp)
// So when DS Medic runs from a DSpico, the menu works, and it is no fault that its file cannot be found.
static void check_picoboot(const dm_vfs *fs, const dm_setup_opts *o, dm_section *s)
{
    if (o->on_dspico && !fs_exists(fs, "/_picoboot.nds", NULL, NULL))
    {
        sec_info(s, "No _picoboot.nds in the card's root");
        sec_note(s, "Your DSpico did start, so nothing is broken: its firmware may start another file.");
        return;
    }
    char title[32], what[64];
    nds_title(fs, "/_picoboot.nds", title, sizeof(title));
    snprintf(what, sizeof(what), "%s (_picoboot.nds)", title[0] ? title : "Pico Launcher");
    check_nds(fs, s, "/_picoboot.nds", what, true);
}

// The files of Pico Loader, which starts the games.
static void check_pico_loader(const dm_vfs *fs, dm_section *s)
{
    bool dir;
    uint32_t bsz;
    check_file(fs, s, "/_pico/picoLoader7.bin", "Pico Loader ARM7", NULL, 1024);
    check_file(fs, s, "/_pico/picoLoader9.bin", "Pico Loader ARM9", NULL, 1024);
    check_file(fs, s, "/_pico/aplist.bin", "AP patch list", N_("not found: some games need it"), 16);
    check_file(fs, s, "/_pico/savelist.bin", "Save type list", N_("not found: some games need it"), 16);
    check_file(fs, s, "/_pico/patchlist.bin", "Patch list", N_("not found: some games need it"), 16);
    if (!fs_exists(fs, "/_pico/biosnds7.rom", &bsz, &dir) || dir)
        sec_kv(s, ST_NONE, "biosnds7.rom", "not found (for DSiWare and encrypted games)");
    else if (bsz == 0x4000)
        sec_pass(s, "biosnds7.rom present");
    else
        sec_warn(s, "biosnds7.rom has wrong size (%lu)", (unsigned long)bsz);
    if (fs_exists(fs, "/_pico/themes", NULL, &dir) && dir)
        sec_kv(s, ST_NONE, "Themes", "installed");
    if (fs_exists(fs, "/_pico/settings.json", NULL, &dir))
        sec_kv(s, ST_NONE, "Settings", "settings.json present");
}

// Which files have to be where, by the projects' own instructions:
//   https://github.com/LNH-team/pico-launcher (README, "Compiling")
//   https://github.com/LNH-team/pico-loader (README, "Compiling"). The loader does start without its three lists, but
//   then some games do not work: see the file NdsLoader.cpp there
static void check_dspico(const dm_vfs *fs, const dm_setup_opts *o, dm_section *s)
{
    bool dir;
    sec_head(s, "DSpico files");
    check_picoboot(fs, o, s);
    if (fs_exists(fs, "/_pico", NULL, &dir) && dir)
        check_pico_loader(fs, s);
    else if (o->on_dspico)
    {
        sec_info(s, "No _pico folder in the card's root");
        sec_note(s, "Pico Launcher needs it to start games. Another menu may do without it.");
    }
    else
    {
        sec_fail(s, "/_pico folder missing");
        sec_note(s, "Copy the Pico Launcher release files to the SD.");
    }
    // Pico Launcher lists no hidden files since 1.2.0, so many people hide its own ones
    bool menu = fs_hidden(fs, "/_picoboot.nds"), folder = fs_hidden(fs, "/_pico");
    if (menu || folder)
        sec_kv(s, ST_NONE, "Hidden files", "%s%s%s (that is fine)", menu ? "_picoboot.nds" : "", menu && folder ? ", " : "",
               folder ? "_pico" : "");
}

// TWiLight Menu++: https://wiki.ds-homebrew.com/twilightmenu/installing-dsi and .../installing-flashcard
void dm_setup_check(const dm_vfs *fs, const dm_setup_opts *o, dm_section *s)
{
    bool dir;
    if (o->target == DM_TARGET_PICO)
    {
        check_dspico(fs, o, s);
        return;
    }

    if (o->target == DM_TARGET_TWL)
    {
        sec_head(s, "TWiLight Menu++");
        bool twl = check_twlm(fs, s);
        if (!twl)
        {
            sec_warn(s, "TWiLight Menu++ folder not found");
            sec_note(s, "Expected /_nds/TWiLightMenu on the SD card.");
        }
        // NAND, Unlaunch and hiyaCFW only exist on a DSi
        bool dsi = (o->dsi_family || o->dsi_mode) && !o->is_3ds;
        check_nds(fs, s, "/BOOT.NDS", dsi ? "BOOT.NDS (Unlaunch target)" : "BOOT.NDS (TWiLight launcher)", false);
        sec_head(s, "nds-bootstrap");
        int r1 = check_nds(fs, s, "/_nds/nds-bootstrap-release.nds", "nds-bootstrap release", false);
        int r2 = check_nds(fs, s, "/_nds/nds-bootstrap-nightly.nds", "nds-bootstrap nightly", false);
        if (r1 == 0 && r2 == 0 && twl)
            sec_warn(s, "nds-bootstrap not found - DS games won't run");

        sec_head(s, "Custom firmware / brick protection");
        if (!dsi)
        {
            if (o->is_3ds)
                sec_info(s, "3DS: keep a GodMode9 NAND backup on your computer");
            else
                sec_info(s, "No NAND on this console: nothing to back up");
            return;
        }
        if (o->nand_known)
        {
            if (o->unlaunch_installed)
                sec_pass(s, "Unlaunch is installed");
            else
                sec_info(s, "Unlaunch not installed");
        }
        if (fs_exists(fs, "/hiya.dsi", NULL, &dir) && !dir)
            sec_info(s, "hiyaCFW found (SDNAND %s)",
                     fs_exists(fs, "/sys/HWINFO_S.dat", NULL, &dir) ? "present" : "missing");
        dm_nb_file nb;
        if (!dm_nand_backup_files(fs, &nb, 1))
        {
            sec_warn(s, "No NAND backup found on the card");
            sec_note(s, "Make one in DSi mode (Repair Mode > Make a NAND backup) and keep a copy on your computer.");
        }
        else
        {
            // only the file's name: other tools name its folder after the console's NAND chip
            const char *name = strrchr(nb.path, '/') + 1;
            if (nb.size < DM_NB_FILE_MIN)
                sec_warn(s, "NAND backup not complete: %s", name);
            else
                sec_pass(s, "NAND backup on the card: %s", name);
        }
    }
}
