// DS Medic - File Check (see filecheck.h).
// SPDX-License-Identifier: MIT
#include "filecheck.h"

#include <stdio.h>
#include <strings.h>

#include "carts.h"

void dm_filesum_init(dm_filesum *f)
{
    memset(f, 0, sizeof(*f));
    f->one_byte = true;
    dm_sha1_init(&f->s1);
    dm_sha256_init(&f->s256);
}

void dm_filesum_add(dm_filesum *f, const void *data, size_t len)
{
    const uint8_t *p = (const uint8_t *)data;
    if (f->size < sizeof(f->head))
        memcpy(f->head + f->size, p, DM_MIN(len, sizeof(f->head) - f->size));
    for (size_t i = 0; f->one_byte && i < len; i++)
        f->one_byte = p[i] == f->head[0];
    f->crc32 = dm_crc32_update(f->crc32, p, len);
    dm_sha1_update(&f->s1, p, len);
    dm_sha256_update(&f->s256, p, len);
    f->size += (uint32_t)len;
}

void dm_filesum_end(dm_filesum *f)
{
    dm_sha1_final(&f->s1, f->sha1);
    dm_sha256_final(&f->s256, f->sha256);
}

static uint32_t part_end(const uint8_t *head, unsigned offset_at, unsigned size_at)
{
    uint32_t o = dm_rd32le(head + offset_at), n = dm_rd32le(head + size_at);
    return n && o < 0x40000000 && n < 0x40000000 ? o + n : 0; // larger than any DS program: not a length
}

void dm_nds_length(const uint8_t *head, uint32_t *run, uint32_t *whole)
{
    *run = DM_MAX(part_end(head, 0x20, 0x2C), part_end(head, 0x30, 0x3C)); // the programs of the two processors
    // a DSi program says at 0x210 how long it is with its DSi part; if that cannot be, 0x80 has the DS part
    uint32_t all = head[0x12] & 2 ? dm_rd32le(head + 0x210) : 0;
    if (all >= 0x40000000 || all < *run)
        all = dm_rd32le(head + 0x80);
    *whole = all < 0x40000000 && all > *run ? all : *run;
}

static bool is_nds(const char *name)
{
    static const char *const k_ends[] = { ".nds", ".dsi", ".srl", ".srldr", ".app" };
    const char *dot = strrchr(name, '.');
    for (unsigned i = 0; dot && i < DM_ARRAY_LEN(k_ends); i++)
        if (!strcasecmp(dot, k_ends[i]))
            return true;
    return false;
}

// "12,345,678"
static void grouped(char *out, size_t len, uint32_t v)
{
    char d[12];
    int n = snprintf(d, sizeof(d), "%lu", (unsigned long)v);
    size_t w = 0;
    for (int i = 0; i < n && w + 2 < len; i++)
    {
        if (i && (n - i) % 3 == 0)
            out[w++] = ',';
        out[w++] = d[i];
    }
    out[w] = 0;
}

static void hex(char *out, const uint8_t *d, size_t n)
{
    for (size_t i = 0; i < n; i++)
        snprintf(out + 2 * i, 3, "%02x", d[i]);
}

static void report_nds(const dm_filesum *f, dm_section *s)
{
    dm_nds_header h;
    char t[24];
    sec_head(s, "DS program");
    if (f->size < 0x200)
    {
        sec_fail(s, 0, "Too short: the header alone takes 512 bytes");
        return;
    }
    dm_nds_header_parse(f->head, sizeof(f->head), &h);
    if (h.title[0])
        sec_kv(s, ST_NONE, "Name inside", "%s", h.title);
    if (h.gamecode[0])
        sec_kv(s, ST_NONE, "Code", "%s", h.gamecode);
    sec_kv(s, ST_NONE, "Made for", "%s", dm_unitcode_name(h.unitcode));
    if (!h.hdr_crc_ok)
    {
        sec_fail(s, 0, "The header is damaged (CRC %04X, it should be %04X)", h.hdr_crc_calc, h.hdr_crc_stored);
        sec_note(s, "Copy or download the file again. Some patched files look like this too.");
        return;
    }
    sec_pass(s, "The header is intact");
    uint32_t run, whole;
    dm_nds_length(f->head, &run, &whole);
    if (f->size < whole)
    {
        grouped(t, sizeof(t), whole - f->size);
        if (f->size < run)
            sec_fail(s, 0, "Cut off: %s bytes are missing at the end, and it cannot start without them", t);
        else
            sec_warn(s, 0, "Cut off: %s bytes are missing at the end", t);
        sec_note(s, "Copy or download the file again, and take the card out safely.");
    }
    else
        sec_pass(s, "Nothing is missing at the end");
}

void dm_filesum_report(const dm_filesum *f, const char *name, const char *same, dm_section *s)
{
    char t[72], u[24];
    sec_head(s, "File");
    sec_kv(s, ST_NONE, "Name", "%s", name);
    grouped(t, sizeof(t), f->size);
    dm_fmt_size(u, sizeof(u), f->size);
    if (f->size < 1024)
        sec_kv(s, ST_NONE, "Size", "%s bytes", t);
    else
        sec_kv(s, ST_NONE, "Size", "%s bytes (%s)", t, u);
    if (same)
        sec_pass(s, "The same, byte for byte, as %s, which you checked before", same);
    if (!f->size)
    {
        sec_fail(s, 0, "The file is empty");
        return;
    }
    if (f->one_byte && f->size > 64)
    {
        sec_fail(s, 0, "There is nothing in it: every byte is %02X", f->head[0]);
        sec_note(s, "Copying it did not work, or the card has lost it. Copy it again and run the storage check.");
    }
    else if (is_nds(name))
        report_nds(f, s);
    sec_head(s, "Checksums");
    sec_note(s, "The same as those of a download: the file is the same, byte for byte.");
    sec_kv(s, ST_NONE, "CRC32", "%08lx", (unsigned long)f->crc32);
    sec_text(s, "SHA-1:");
    hex(t, f->sha1, 20);
    sec_note(s, "%.20s", t);
    sec_note(s, "%.20s", t + 20);
    sec_text(s, "SHA-256 (GitHub lists it):");
    hex(t, f->sha256, 32);
    sec_note(s, "%.32s", t);
    sec_note(s, "%.32s", t + 32);
}

size_t dm_filesum_text(const dm_filesum *f, const char *name, char *out, size_t len)
{
    char h1[41], h2[65];
    hex(h1, f->sha1, 20);
    hex(h2, f->sha256, 32);
    int n = snprintf(out, len, "%s\n%lu bytes\nCRC32: %08lx\nSHA-1: %s\nSHA-256: %s", name, (unsigned long)f->size,
                     (unsigned long)f->crc32, h1, h2);
    return n > 0 && (size_t)n < len ? (size_t)n : 0;
}
