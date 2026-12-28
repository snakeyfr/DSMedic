// DS Medic on the console - the DSi's internal storage (NAND, an eMMC chip).
// Reading is always possible. Writing is locked in the driver and only opened
// for the moment of a repair, and only inside the two partitions with files.
// SPDX-License-Identifier: MIT
#include "ds.h"
#include "console.h"
#include "dsinand.h"

#include <string.h>

#include <nds/arm9/sdmmc.h>

static bool nand_dec_read(void *ctx, uint32_t sector, uint32_t count, void *buf)
{
    (void)ctx;
    return ds_bounce_read(nand_ReadSectorsCrypt, sector, count, buf);
}

static dm_blockdev g_bd_nand;

const dm_blockdev *plat_bd_nand(void)
{
    if (!isDSiMode() || nand_GetSectors() == 0)
        return NULL;
    g_bd_nand.read = nand_dec_read;
    g_bd_nand.ctx = NULL;
    g_bd_nand.num_sectors = nand_GetSectors();
    return &g_bd_nand;
}

bool plat_nand_raw(uint32_t sector, void *buf512)
{
    if (!isDSiMode())
        return false;
    return ds_bounce_read(nand_ReadSectors, sector, 1, buf512);
}

bool plat_nand_chip_read(uint32_t sector, uint32_t count, void *buf, uint32_t *status)
{
    static dm_arm7_info a7;
    *status = 0;
    if (!isDSiMode())
        return false;
    const bool ok = nand_ReadSectors(sector, count, buf);
    if (ds_arm7_call(DM_CMD_NAND_STATUS, !ok, NULL, 0, &a7))
        *status = a7.nand_status;
    return ok;
}

// The NAND may only be written inside the two FAT partitions, never at the
// partition table, the boot loader area or a partition boot sector.
static bool nand_write_allowed(uint32_t sector, uint32_t count)
{
    uint32_t end = sector + count;
    if (end < sector)
        return false;
    bool p0 = sector > DM_DSI_P0_LBA && end <= DM_DSI_P0_LBA + DM_DSI_P0_SIZE;
    bool p1 = sector > DM_DSI_P1_LBA && end <= DM_DSI_P1_LBA + DM_DSI_P1_SIZE;
    return p0 || p1;
}

static bool nand_dec_write(void *ctx, uint32_t sector, uint32_t count, const void *buf)
{
    (void)ctx;
    const DISC_INTERFACE *io = get_io_dsinand();
    if (!isDSiMode() || !io || !io->writeSectors || !nand_write_allowed(sector, count))
        return false;
    const uint8_t *src = buf;
    bool ok = true;
    nand_WriteProtect(false); // only for this call
    while (count && ok)
    {
        uint32_t n = count > BOUNCE_SECTORS ? BOUNCE_SECTORS : count;
        memcpy(ds_bounce, src, n * 512);
        ok = io->writeSectors(sector, n, ds_bounce);
        src += n * 512;
        sector += n;
        count -= n;
    }
    nand_WriteProtect(true);
    return ok;
}

static dm_blockdev g_bd_nand_rw;

const dm_blockdev *plat_bd_nand_rw(void)
{
    const dm_blockdev *ro = plat_bd_nand();
    if (!ro)
        return NULL;
    g_bd_nand_rw = *ro;
    g_bd_nand_rw.write = nand_dec_write;
    return &g_bd_nand_rw;
}

bool plat_nand_raw_read(uint32_t sector, uint32_t count, void *buf)
{
    if (!isDSiMode())
        return false;
    return ds_bounce_read(nand_ReadSectors, sector, count, buf);
}

bool plat_nand_footer(uint8_t out[64])
{
    static dm_arm7_info a7;
    bool ok = isDSiMode() && ds_arm7_call(DM_CMD_NAND_FOOTER, 0, NULL, 0, &a7) && a7.footer_ok;
    if (ok)
        memcpy(out, a7.footer, 64);
    // The footer holds the console ID: wipe every other copy right away.
    memset(&a7, 0, sizeof(a7));
    ds_arm7_wipe();
    return ok;
}
