// DS Medic - what the NAND chip and the SD card say about themselves (their
// CID): manufacturer, name, date.
//
// Sources: GBATEK, "DSi eMMC CID", for the manufacturers of the NAND chips.
// SPDX-License-Identifier: MIT
#include "console.h"
#include "lang.h"

#include <string.h>

const char *dm_mmc_vendor(uint8_t mid)
{
    switch (mid)
    {
        case 0x02:
        case 0x11:
            return "Toshiba/Kioxia";
        case 0x13:
            return "Micron";
        case 0x15:
            return "Samsung";
        case 0x45:
            return "SanDisk";
        case 0x70:
            return "Kingston";
        case 0x90:
            return "SK Hynix";
        case 0xFE:
            return "ST/Numonyx";
        default:
            return "Unknown";
    }
}

bool dm_cid_decode(const uint8_t be[16], dm_mmc_cid *o)
{
    memset(o, 0, sizeof(*o));
    o->mid = be[0];
    o->oid = be[2];
    memcpy(o->pnm, be + 3, 6);
    o->pnm[6] = '\0';
    o->prv = be[9];
    o->psn = dm_rd32be(be + 10);
    o->month = be[14] >> 4;
    o->year = 1997 + (be[14] & 0xF);
    bool printable = true;
    for (int i = 0; i < 6; i++)
    {
        uint8_t ch = (uint8_t)o->pnm[i];
        if (ch == 0)
            break;
        if (ch < 0x20 || ch > 0x7E)
            printable = false;
    }
    o->valid = printable && o->mid != 0x00 && o->mid != 0xFF && o->month >= 1 && o->month <= 12;
    return o->valid;
}

void dm_cid_from_raw(const uint8_t raw[16], uint8_t be[16])
{
    // The DSi SD/MMC controller returns the 120 CID bits without the CRC,
    // little-endian: raw[0] = bits 15..8 (MDT) ... raw[14] = bits 127..120.
    for (int i = 0; i < 15; i++)
        be[i] = raw[14 - i];
    be[15] = 0;
}

bool dm_emmc_cid(const dm_hwinfo *hw, dm_mmc_cid *cid)
{
    const dm_arm7_info *a7 = &hw->a7;
    uint8_t be[16];
    bool ok = false;
    memset(cid, 0, sizeof(*cid));
    if (a7->cid_parsed_ok)
        ok = dm_cid_decode(a7->cid_parsed, cid);
    if (!ok && a7->cid_ok)
    {
        dm_cid_from_raw(a7->cid, be);
        ok = dm_cid_decode(be, cid);
    }
    if (!ok && a7->cid_ok)
        ok = dm_cid_decode(a7->cid, cid);
    return ok;
}

void dm_emmc_describe(const dm_hwinfo *hw, dm_section *s, bool privacy)
{
    const dm_arm7_info *a7 = &hw->a7;
    if (!a7->cid_ok && !a7->cid_parsed_ok)
    {
        sec_kv(s, ST_NONE, "eMMC CID", "not available");
        return;
    }
    dm_mmc_cid cid;
    bool ok = dm_emmc_cid(hw, &cid);
    if (!ok)
    {
        sec_kv(s, ST_NONE, "eMMC CID", "present (unrecognised layout)");
        return;
    }
    sec_kv(s, ST_NONE, "eMMC vendor", "%s (MID %02X, OID %02X)", dm_mmc_vendor(cid.mid), cid.mid, cid.oid);
    sec_kv(s, ST_NONE, "eMMC product", "%s rev %u.%u", cid.pnm, cid.prv >> 4, cid.prv & 15);
    sec_kv(s, ST_NONE, "eMMC made", "%02d/%04d", cid.month, cid.year);
    if (privacy)
        sec_kv(s, ST_NONE, "eMMC serial", "(hidden)");
    else
        sec_kv(s, ST_NONE, "eMMC serial", "%08lX", (unsigned long)cid.psn);
}

bool dm_sd_cid_decode(const uint8_t be[16], dm_sd_cid *o)
{
    // SD CID: MID[127:120] OID[119:104] PNM[103:64] PRV[63:56] PSN[55:24]
    // reserved[23:20] MDT[19:8] (year offset 2000, month) CRC[7:1]
    memset(o, 0, sizeof(*o));
    o->mid = be[0];
    o->oid[0] = (char)be[1];
    o->oid[1] = (char)be[2];
    memcpy(o->pnm, be + 3, 5);
    o->prv = be[8];
    o->psn = dm_rd32be(be + 9);
    uint16_t mdt = (uint16_t)(((be[13] & 0x0F) << 8) | be[14]);
    o->year = 2000 + (mdt >> 4);
    o->month = mdt & 0xF;
    bool printable = true;
    for (int i = 0; i < 5; i++)
    {
        uint8_t ch = (uint8_t)o->pnm[i];
        if (ch < 0x20 || ch > 0x7E)
        {
            printable = false;
            o->pnm[i] = '?';
        }
    }
    for (int i = 0; i < 2; i++)
        if ((uint8_t)o->oid[i] < 0x20 || (uint8_t)o->oid[i] > 0x7E)
            o->oid[i] = '?';
    o->valid = printable && o->month >= 1 && o->month <= 12 && o->year <= 2099;
    return o->valid;
}

const char *dm_sd_vendor(uint8_t mid)
{
    switch (mid)
    {
        case 0x01:
            return "Panasonic";
        case 0x02:
            return "Toshiba/Kioxia";
        case 0x03:
            return "SanDisk";
        case 0x1B:
            return "Samsung";
        case 0x1D:
            return "ADATA";
        case 0x27:
            return "Phison";
        case 0x28:
            return "Lexar";
        case 0x31:
            return "Silicon Power";
        case 0x41:
            return "Kingston";
        case 0x74:
            return "Transcend";
        case 0x76:
            return "Patriot";
        case 0x82:
            return "Sony";
        default:
            return N_("unknown/unbranded");
    }
}

void dm_sdcard_describe(const dm_hwinfo *hw, dm_section *s, bool privacy)
{
    const dm_arm7_info *a7 = &hw->a7;
    if (!a7->sd_cid_ok)
        return;
    dm_sd_cid cid;
    if (!dm_sd_cid_decode(a7->sd_cid, &cid))
    {
        sec_kv(s, ST_NONE, "SD card CID", "present (unrecognised layout)");
        return;
    }
    sec_kv(s, ST_NONE, "SD vendor", "%s (MID %02X, OEM \"%s\")", dm_sd_vendor(cid.mid), cid.mid, cid.oid);
    sec_kv(s, ST_NONE, "SD product", "%s rev %u.%u", cid.pnm, cid.prv >> 4, cid.prv & 15);
    sec_kv(s, ST_NONE, "SD made", "%02d/%04d", cid.month, cid.year);
    if (privacy)
        sec_kv(s, ST_NONE, "SD serial", "(hidden)");
    else
        sec_kv(s, ST_NONE, "SD serial", "%08lX", (unsigned long)cid.psn);
    if (cid.mid == 0x00 || cid.mid == 0xFF)
        sec_note(s, "No manufacturer ID: typical of unbranded or counterfeit cards.");
}

void dm_sdcard_privacy(const dm_hwinfo *hw, dm_section *s, bool privacy)
{
    dm_sd_cid cid;
    if (!hw->a7.sd_cid_ok || !dm_sd_cid_decode(hw->a7.sd_cid, &cid))
        return;
    if (privacy)
        sec_set_kv(s, "SD serial", "(hidden)");
    else
        sec_set_kv(s, "SD serial", "%08lX", (unsigned long)cid.psn);
}
