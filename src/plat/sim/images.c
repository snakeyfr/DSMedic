// DS Medic in the simulator - the disk images that stand for the card and the
// NAND, and the faults that happen to them: failing and wrong writes, a power
// cut, a fake card.
// SPDX-License-Identifier: MIT
#include "sim.h"

#include <stdio.h>
#include <string.h>
#include <sys/stat.h>

img_t img_card, img_nand;
dm_blockdev bd_card, bd_nand;

// Where the sector of a fake card really is; UINT32_MAX: nowhere.
static uint32_t fake_card(const img_t *im, uint32_t sector)
{
    if (im != &img_card)
        return sector;
    if (O.card_repeat_mb)
        sector %= (uint32_t)O.card_repeat_mb * 2048;
    return O.card_lost_mb && sector >= (uint32_t)O.card_lost_mb * 2048 ? UINT32_MAX : sector;
}

static bool in_range(uint32_t sector, uint32_t count, long bad, long bad_n)
{
    return sector < bad + bad_n && sector + count > bad;
}

static bool nand_fails(uint32_t sector, uint32_t count)
{
    for (int i = 0; i < O.nand_bads; i++)
        if (in_range(sector, count, O.nand_bad[i], O.nand_bad_n[i]))
            return true;
    const bool shaky = O.nand_shaky && in_range(sector, count, O.nand_shaky, 1);
    if (shaky)
        O.nand_shaky = 0;
    return shaky;
}

bool img_read(void *ctx, uint32_t sector, uint32_t count, void *buf)
{
    img_t *im = ctx;
    if (!im->f || sector + count > im->sectors)
        return false;
    sim_us += (uint64_t)O.io_us * count;
    if (im == &img_nand && nand_fails(sector, count))
    {
        sim_us += 1000000; // so long the driver waits for the chip
        return false;
    }
    if (im == &img_card && in_range(sector, count, O.card_bad, O.card_bad_n))
        return false;
    if (im == &img_card && (O.card_lost_mb || O.card_repeat_mb))
    {
        for (uint32_t i = 0; i < count; i++)
        {
            uint8_t *out = (uint8_t *)buf + i * 512;
            uint32_t at = fake_card(im, sector + i);
            memset(out, 0, 512);
            if (at != UINT32_MAX && (fseeko(im->f, (off_t)at * 512, SEEK_SET) != 0 || fread(out, 512, 1, im->f) != 1))
                return false;
        }
        return true;
    }
    if (fseeko(im->f, (off_t)sector * 512, SEEK_SET) != 0)
        return false;
    return fread(buf, 512, count, im->f) == count;
}

// Device writes (Repair Mode), with fault injection for the tests.
static long g_writes;
static bool g_writes_broken;

bool plat_sim_fault(const char *name)
{
    for (int i = 0; i < O.nfaults; i++)
        if (strcmp(O.faults[i], name) == 0)
        {
            sim_note("fault %s", name);
            return true;
        }
    return false;
}

bool img_write(void *ctx, uint32_t sector, uint32_t count, const void *buf)
{
    img_t *im = ctx;
    if (!im->f || !O.writable || sector + count > im->sectors)
        return false;
    for (uint32_t i = 0; i < count; i++)
    {
        long n = ++g_writes;
        const uint8_t *src = (const uint8_t *)buf + i * 512;
        uint8_t tmp[512];
        if (g_writes_broken)
        {
            sim_note("write %ld sector %lu: refused (device broken)", n, (unsigned long)(sector + i));
            return false;
        }
        if (O.power_at && n == O.power_at)
            power_button();
        if (O.cut_power && n == O.cut_power)
        {
            // half of the sector reaches the medium, then the power goes
            if (fseeko(im->f, (off_t)(sector + i) * 512, SEEK_SET) == 0 && fread(tmp, 1, 512, im->f) == 512)
            {
                memcpy(tmp, src, 256);
                fseeko(im->f, (off_t)(sector + i) * 512, SEEK_SET);
                fwrite(tmp, 1, 512, im->f);
                fflush(im->f);
            }
            sim_note("write %ld sector %lu: power cut", n, (unsigned long)(sector + i));
            finish(3, "power cut");
        }
        if (O.fail_write && n >= O.fail_write && n < O.fail_write + O.fail_write_n)
        {
            sim_note("write %ld sector %lu: injected failure", n, (unsigned long)(sector + i));
            if (O.fail_restore)
                g_writes_broken = true;
            return false;
        }
        if (O.corrupt_write && n >= O.corrupt_write && n < O.corrupt_write + O.corrupt_write_n)
        {
            memcpy(tmp, src, 512);
            tmp[17] ^= 0x5A;
            src = tmp;
            sim_note("write %ld sector %lu: injected corruption", n, (unsigned long)(sector + i));
            if (O.fail_restore)
                g_writes_broken = true;
        }
        uint32_t at = fake_card(im, sector + i);
        if (at == UINT32_MAX)
            continue; // lost, and a fake card does not say so
        if (fseeko(im->f, (off_t)at * 512, SEEK_SET) != 0 || fwrite(src, 1, 512, im->f) != 512)
            return false;
    }
    return fflush(im->f) == 0;
}

static void img_open(img_t *im, dm_blockdev *bd, const char *path)
{
    im->f = fopen(path, O.writable ? "r+b" : "rb");
    if (!im->f)
        die("cannot open image %s", path);
    fseeko(im->f, 0, SEEK_END);
    im->sectors = (uint32_t)(ftello(im->f) / 512);
    bd->read = img_read;
    bd->ctx = im;
    bd->num_sectors = im->sectors;
}

void open_images(void)
{
    if (O.sd[0])
        img_open(&img_card, &bd_card, O.sd);
    if (O.nand[0] && prof_dsi_mode())
        img_open(&img_nand, &bd_nand, O.nand);
    dm_dldi_info d;
    plat_dldi(&d);
    if (O.root[0] && (on_dsi_sd() || dm_dldi_patched(&d))) // no driver, no card
    {
        mkdir(O.root, 0777);
        snprintf(card_root, sizeof(card_root), "%s/", O.root);
    }
}
