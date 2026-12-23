// DS Medic - ROM headers, DLDI info and setup checks.
// SPDX-License-Identifier: MIT
#include "carts.h"

#include <stdio.h>

#include "hash.h"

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
            return "unknown";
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
static int check_nds(const dm_vfs *fs, dm_section *s, const char *path, const char *what, bool required, int pen)
{
    uint32_t size;
    bool dir;
    if (!fs_exists(fs, path, &size, &dir) || dir)
    {
        if (required)
            sec_fail(s, pen, "%s missing (%s)", what, path);
        else
            sec_kv(s, ST_NONE, what, "not found");
        return 0;
    }
    uint8_t h[0x200];
    dm_nds_header nh;
    if (size < 0x200 || fs->read(fs->ctx, path, 0, h, sizeof(h)) != (int32_t)sizeof(h) ||
        !dm_nds_header_parse(h, sizeof(h), &nh))
    {
        sec_fail(s, pen, "%s is damaged (bad header)", what);
        return -1;
    }
    char sz[24];
    dm_fmt_size(sz, sizeof(sz), size);
    if (size < nh.arm9_size)
    {
        sec_fail(s, pen, "%s is truncated (%s)", what, sz);
        return -1;
    }
    sec_pass(s, "%s OK (%s, header CRC %04X)", what, sz, nh.hdr_crc_stored);
    return 1;
}

static void check_file(const dm_vfs *fs, dm_section *s, const char *path, const char *what, bool required, int pen,
                       uint32_t min_size)
{
    uint32_t size;
    bool dir;
    if (!fs_exists(fs, path, &size, &dir) || dir)
    {
        if (required)
            sec_fail(s, pen, "%s missing (%s)", what, path);
        else
            sec_kv(s, ST_NONE, what, "not found (optional)");
        return;
    }
    if (size < min_size)
        sec_fail(s, pen, "%s looks truncated (%lu bytes)", what, (unsigned long)size);
    else
        sec_pass(s, "%s present (%lu bytes)", what, (unsigned long)size);
}

static bool find_nand_backup(const dm_vfs *fs, char *name, size_t len)
{
    if (!fs->list)
        return false;
    char n[64];
    uint32_t size;
    bool dir;
    for (int i = 0; i < 512 && fs->list(fs->ctx, "/", i, n, sizeof(n), &size, &dir); i++)
    {
        if (dir || size < 0xF000000u || size > 0xF600000u)
            continue;
        dm_strlcpy(name, n, len);
        return true;
    }
    return false;
}

static bool check_twlm(const dm_vfs *fs, dm_section *s)
{
    bool dir;
    if (!fs_exists(fs, "/_nds/TWiLightMenu", NULL, &dir) || !dir)
        return false;
    check_nds(fs, s, "/_nds/TWiLightMenu/main.srldr", "TWiLight main menu", true, 20);
    check_file(fs, s, "/_nds/TWiLightMenu/settings.ini", "TWiLight settings", false, 3, 1);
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

void dm_setup_check(const dm_vfs *fs, const dm_setup_opts *o, dm_section *s)
{
    bool dir;
    if (o->target == DM_TARGET_PICO)
    {
        sec_head(s, "DSpico files");
        check_nds(fs, s, "/_picoboot.nds", "Pico Launcher (_picoboot.nds)", true, 30);
        if (!fs_exists(fs, "/_pico", NULL, &dir) || !dir)
        {
            sec_fail(s, 30, "/_pico folder missing");
            sec_note(s, "Copy the Pico Launcher release files to the SD.");
        }
        else
        {
            check_file(fs, s, "/_pico/picoLoader7.bin", "Pico Loader ARM7", true, 25, 1024);
            check_file(fs, s, "/_pico/picoLoader9.bin", "Pico Loader ARM9", true, 25, 1024);
            check_file(fs, s, "/_pico/aplist.bin", "AP patch list", false, 5, 16);
            check_file(fs, s, "/_pico/savelist.bin", "Save type list", false, 5, 16);
            check_file(fs, s, "/_pico/patchlist.bin", "Patch list", false, 5, 16);
            uint32_t bsz;
            if (fs_exists(fs, "/_pico/biosnds7.rom", &bsz, &dir) && !dir)
            {
                if (bsz == 0x4000)
                    sec_pass(s, "biosnds7.rom present (DSiWare support)");
                else
                    sec_warn(s, 5, "biosnds7.rom has wrong size (%lu)", (unsigned long)bsz);
            }
            else
                sec_kv(s, ST_NONE, "biosnds7.rom", "not found (needed for DSiWare)");
            if (fs_exists(fs, "/_pico/themes", NULL, &dir) && dir)
                sec_kv(s, ST_NONE, "Themes", "installed");
            if (fs_exists(fs, "/_pico/settings.json", NULL, &dir))
                sec_kv(s, ST_NONE, "Settings", "settings.json present");
        }
        return;
    }

    if (o->target == DM_TARGET_TWL)
    {
        sec_head(s, "TWiLight Menu++");
        bool twl = check_twlm(fs, s);
        if (!twl)
        {
            sec_warn(s, 10, "TWiLight Menu++ folder not found");
            sec_note(s, "Expected /_nds/TWiLightMenu on the SD card.");
        }
        // NAND, Unlaunch and hiyaCFW only exist on a DSi
        bool dsi = (o->dsi_family || o->dsi_mode) && !o->is_3ds;
        check_nds(fs, s, "/BOOT.NDS", dsi ? "BOOT.NDS (Unlaunch target)" : "BOOT.NDS (TWiLight launcher)", false, 10);
        sec_head(s, "nds-bootstrap");
        int r1 = check_nds(fs, s, "/_nds/nds-bootstrap-release.nds", "nds-bootstrap release", false, 15);
        int r2 = check_nds(fs, s, "/_nds/nds-bootstrap-nightly.nds", "nds-bootstrap nightly", false, 15);
        if (r1 == 0 && r2 == 0 && twl)
            sec_warn(s, 15, "nds-bootstrap not found - DS games won't run");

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
        char nb[64];
        if (find_nand_backup(fs, nb, sizeof(nb)))
            sec_pass(s, "NAND backup on SD: %s", nb);
        else
        {
            sec_warn(s, 5, "No NAND backup found in the SD root");
            sec_note(s, "Make one (e.g. with Unlaunch/GodMode9i) and keep a copy on your computer.");
        }
    }
}
