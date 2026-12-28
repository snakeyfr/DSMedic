// DS Medic in the simulator - the DSi's NAND: a disk image, with made-up
// encryption for what is read as it is on the chip.
// SPDX-License-Identifier: MIT
#include "sim.h"
#include "dsinand.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

const dm_blockdev *plat_bd_nand(void)
{
    return img_nand.f ? &bd_nand : NULL;
}

// Same hard limits as on the console: only inside the two FAT partitions.
static bool nand_write_guard(void *ctx, uint32_t sector, uint32_t count, const void *buf)
{
    uint32_t end = sector + count;
    bool p0 = sector > DM_DSI_P0_LBA && end <= DM_DSI_P0_LBA + DM_DSI_P0_SIZE;
    bool p1 = sector > DM_DSI_P1_LBA && end <= DM_DSI_P1_LBA + DM_DSI_P1_SIZE;
    if (end < sector || !(p0 || p1))
    {
        sim_note("NAND write to sector %lu refused by the guard", (unsigned long)sector);
        return false;
    }
    return img_write(ctx, sector, count, buf);
}

static dm_blockdev g_bd_nand_rw;

const dm_blockdev *plat_bd_nand_rw(void)
{
    if (!img_nand.f)
        return NULL;
    g_bd_nand_rw = bd_nand;
    g_bd_nand_rw.write = nand_write_guard;
    return &g_bd_nand_rw;
}

// The simulated NAND "encryption": decrypted image XOR a per-sector stream.
static void nand_keystream(uint32_t sector, uint8_t *b)
{
    uint32_t x = 0x9E3779B9u ^ (sector * 2654435761u);
    for (int i = 0; i < 512; i++)
    {
        x ^= x << 13;
        x ^= x >> 17;
        x ^= x << 5;
        b[i] = (uint8_t)x;
    }
}

bool plat_nand_raw_read(uint32_t sector, uint32_t count, void *buf)
{
    uint8_t *b = buf;
    if (!prof_dsi_mode() || !img_nand.f)
        return false;
    if (!img_read(&img_nand, sector, count, buf))
        return false;
    uint8_t ks[512];
    for (uint32_t s = 0; s < count; s++)
    {
        nand_keystream(sector + s, ks);
        for (int i = 0; i < 512; i++)
            b[s * 512 + i] ^= ks[i];
    }
    return true;
}

bool plat_nand_chip_read(uint32_t sector, uint32_t count, void *buf, uint32_t *status)
{
    const bool ok = plat_nand_raw_read(sector, count, buf);
    *status = 0xB00 | (ok ? 0 : 1u << 21); // in its "data" state, and "ECC failed"
    return ok;
}

bool plat_nand_raw(uint32_t sector, void *buf512)
{
    uint8_t *b = buf512;
    if (!prof_dsi_mode())
        return false;
    if (O.prof == P_3DS)
    {
        memset(b, 0, 512);
        memcpy(b + 0x100, "NCSD", 4);
        return true;
    }
    if (img_nand.f)
        return plat_nand_raw_read(sector, 1, buf512);
    nand_keystream(sector, b); // looks like ciphertext
    return true;
}

bool plat_nand_footer(uint8_t out[64])
{
    if (!prof_dsi_mode() || O.prof == P_3DS)
        return false;
    memset(out, 0, 64);
    memcpy(out, "DSi eMMC CID/CPU", 16);
    memcpy(out + 16, sim_a7.cid, 16);
    static const uint8_t fake_id[8] = { 0x5A, 0x1D, 0xC0, 0xDE, 0x01, 0x23, 0x10, 0x08 }; // not a real console
    memcpy(out + 32, fake_id, 8);
    return true;
}

// A NAND backup as other tools make one: the NAND as it is read (encrypted), then the footer.
void save_nand(void)
{
    static uint8_t b[256 * 512];
    FILE *f = fopen(O.save_nand, "wb");
    if (!f)
        die("cannot create %s", O.save_nand);
    for (uint32_t s = 0; s < img_nand.sectors; s += 256)
        if (!plat_nand_raw_read(s, 256, b) || fwrite(b, 512, 256, f) != 256)
            die("cannot write %s", O.save_nand);
    if (!plat_nand_footer(b) || fwrite(b, 1, 64, f) != 64 || fclose(f) != 0)
        die("cannot write %s", O.save_nand);
    exit(0);
}
