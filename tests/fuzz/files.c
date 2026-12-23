// DS Medic - tests with broken data: the firmware chip, game cards and programs, system files and packed data.
// SPDX-License-Identifier: MIT
#include "carts.h"
#include "dsinand.h"
#include "filecheck.h"
#include "firmware.h"
#include "flashcart.h"
#include "fuzz.h"
#include "gamecard.h"
#include "inflate.h"
#include "nandbackup.h"
#include "qr.h"
#include "touch.h"

// The data in memory of its own: reading past its end is noticed.
static uint8_t *own_copy(pieces *d, size_t *n)
{
    uint8_t *p = malloc(d->left + 1);
    MUST(p != NULL);
    *n = take(d, p, d->left);
    return realloc(p, *n ? *n : 1);
}

void fuzz_firmware(const uint8_t *data, size_t n)
{
    pieces d = { data, n };
    // The chip holds 4 to 512 KB, but only its start and its end are read: the data describes these.
    static const uint32_t k_size[] = { 0x40000, 0x20000, 0x80000, 0x1000, 0x200, 0x400 };
    uint32_t size = k_size[take8(&d) % 6];
    uint8_t *fw = calloc(1, size);
    MUST(fw != NULL);
    take(&d, fw, DM_MIN(size, 0x200u));
    uint32_t user = dm_fw_user_offset(fw);
    if (user < size)
        take(&d, fw + user, DM_MIN(size - user, 0x200u));
    uint32_t slots = size > 0x600 ? size - 0x600 : 0;
    take(&d, fw + slots, DM_MIN(size - slots, 0x600u));

    static dm_fw_info fi;
    if (dm_fw_parse(fw, size, &fi))
    {
        MUST(fi.n_ap >= 0 && fi.n_ap <= 6 && fi.active >= -1 && fi.active < 2);
        dm_section s;
        sec_init(&s, "firmware", "Firmware", 10);
        dm_fw_check(&fi, &s);
        look_at_section(&s);
        sec_init(&s, "firmware", "Firmware", 0);
        dm_fw_describe(&fi, &s, false);
        dm_fw_describe_wifi(&fi, &s, false);
        look_at_section(&s);
        char why[120];
        dm_fw_calibration_quality(&fi.us, why, sizeof(why));
        dm_fw_is_3ds(&fi);
    }
    if (size >= 0x200)
    {
        MUST(dm_fw_quick_color(fw) < 16);
        MUST(dm_fw_quick_language(fw) < 8);
    }
    dm_fw_read_size(take32(&d), fw);
    free(fw);
}

void fuzz_programs(const uint8_t *data, size_t n)
{
    pieces d = { data, n };
    uint8_t head[0x220] = { 0 };
    take(&d, head, sizeof(head));
    dm_nds_header h;
    if (dm_nds_header_parse(head, 0x200, &h))
        MUST(memchr(h.title, 0, sizeof(h.title)) && memchr(h.gamecode, 0, sizeof(h.gamecode)));
    dm_unitcode_name(h.unitcode);
    dm_gba_header g;
    dm_gba_header_parse(head, &g);
    uint32_t run, whole;
    dm_nds_length(head, &run, &whole);
    MUST(whole >= run);

    dm_gamecard card;
    memset(&card, 0, sizeof(card));
    for (int i = 0; i < 4; i++)
    {
        if (i == 2)
            head[take8(&d)] ^= take8(&d);
        dm_gamecard_add(&card, head);
    }
    dm_section s;
    sec_init(&s, "gamecard", "Game Card", 0);
    dm_gamecard_report(&card, &s);
    look_at_section(&s);

    static dm_filesum f;
    dm_filesum_init(&f);
    size_t len;
    uint8_t *p = own_copy(&d, &len);
    dm_filesum_add(&f, p, len / 2);
    dm_filesum_add(&f, p + len / 2, len - len / 2);
    dm_filesum_end(&f);
    sec_init(&s, "files", "File Check", 0);
    dm_filesum_report(&f, "game.nds", NULL, &s);
    look_at_section(&s);

    // a flashcart's driver
    dm_dldi_info di;
    memset(&di, 0, sizeof(di));
    di.present = true;
    memcpy(di.name, head, sizeof(di.name) - 1);
    memcpy(di.io_type, head + 60, 4);
    dm_flashcart fc;
    dm_flashcart_identify(&di, false, &fc);
    sec_init(&s, "flashcart", "Flashcart", 0);
    dm_dldi_describe(&di, &s);
    dm_flashcart_check(&fc, NULL, false, false, &s);
    look_at_section(&s);
    free(p);
}

void fuzz_packed(const uint8_t *data, size_t n)
{
    pieces d = { data, n };
    uint8_t what = take8(&d);
    uint16_t size = take16(&d);
    size_t len;
    uint8_t *p = own_copy(&d, &len);
    uint8_t *out = malloc(size + 1u);
    MUST(out != NULL);
    switch (what % 4)
    {
    case 0:
        dm_inflate(p, len, out, size);
        break;
    case 1:
    {
        uint64_t tid, csize;
        uint16_t version, count;
        uint32_t cid, at, flen;
        uint8_t sha[20];
        dm_unlaunch u;
        dm_tmd_parse(p, (uint32_t)len, &tid, &version, &count, &cid, &csize, sha);
        dm_unlaunch_detect(p, (uint32_t)len, &u);
        MUST(memchr(u.version, 0, sizeof(u.version)));
        if (dm_narc_find(p, (uint32_t)len, "version.bin", &at, &flen))
            MUST(at <= len && flen <= len - at);
        char ver[16];
        int major, minor;
        if (dm_verdata_parse(p, (uint32_t)len, ver, sizeof(ver), &major, &minor))
            MUST(memchr(ver, 0, sizeof(ver)));
        dm_dsi_settings_ok(p, (uint32_t)len);
        break;
    }
    case 2:
    {
        static dm_qr q;
        int ecc = size & 1, max = 1 + size / 2 % DM_QR_MAX_VERSION;
        if (dm_qr_encode(p, len, ecc, max, &q))
            MUST(q.version <= max && q.size == 17 + 4 * q.version && (int)len <= dm_qr_capacity(q.version, ecc));
        else
            MUST((int)len > dm_qr_capacity(max, ecc));
        break;
    }
    default:
    {
        char *text = malloc(len + 1);
        uint8_t sha1[20];
        MUST(text != NULL);
        memcpy(text, p, len);
        text[len] = 0;
        dm_sha1_text(text, sha1);
        free(text);
        break;
    }
    }
    free(out);
    free(p);
}
