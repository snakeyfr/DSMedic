// DS Medic on the console - the memory card that DS Medic runs from: its
// sectors, its free space and the flashcart driver.
// SPDX-License-Identifier: MIT
#include "ds.h"

#include <stdio.h>
#include <string.h>
#include <strings.h>
#include <sys/statvfs.h>

#include <fat.h>
#include <nds/arm9/dldi.h>
#include <nds/arm9/sdmmc.h>

uint8_t ds_bounce[BOUNCE_SECTORS * 512] __attribute__((aligned(32)));

bool ds_bounce_read(sector_reader rd, uint32_t sector, uint32_t count, void *buf)
{
    uint8_t *dst = buf;
    while (count)
    {
        uint32_t n = count > BOUNCE_SECTORS ? BOUNCE_SECTORS : count;
        if (((uintptr_t)dst & 31) == 0 && memBufferIsInMainRam(dst, n * 512))
        {
            if (!rd(sector, n, dst))
                return false;
        }
        else
        {
            if (!rd(sector, n, ds_bounce))
                return false;
            memcpy(dst, ds_bounce, n * 512);
        }
        dst += n * 512;
        sector += n;
        count -= n;
    }
    return true;
}

static const DISC_INTERFACE *g_card_if;

const DISC_INTERFACE *ds_card_iface(void)
{
    if (g_card_if)
        return g_card_if;
    if (strncmp(ds_root, "sd:", 3) == 0)
        g_card_if = get_io_dsisd();
    else if (strncmp(ds_root, "fat:", 4) == 0)
        g_card_if = dldiGetInternal();
    return g_card_if;
}

static bool card_read(void *ctx, uint32_t sector, uint32_t count, void *buf)
{
    (void)ctx;
    const DISC_INTERFACE *io = ds_card_iface();
    if (!io || !io->readSectors)
        return false;
    return ds_bounce_read(io->readSectors, sector, count, buf);
}

static dm_blockdev g_bd_card;

const dm_blockdev *plat_bd_card(void)
{
    if (!ds_card_iface())
        return NULL;
    g_bd_card.read = card_read;
    g_bd_card.ctx = NULL;
    g_bd_card.num_sectors = strncmp(ds_root, "sd:", 3) == 0 ? sdmmc_GetSectors() : 0;
    return &g_bd_card;
}

const char *plat_root(void)
{
    return ds_root;
}

bool plat_self_path(char *out, size_t len)
{
    size_t rl = strlen(ds_root);
    if (!ds_argv0[0] || rl < 2 || strncasecmp(ds_argv0, ds_root, rl) != 0)
        return false;
    int n = snprintf(out, len, "/%s", ds_argv0 + rl);
    return n > 1 && (size_t)n < len;
}

bool plat_file_hidden(const char *path)
{
    int attr = FAT_getAttr(path);
    return attr >= 0 && (attr & ATTR_HIDDEN);
}

const char *plat_root_name(void)
{
    if (strncmp(ds_root, "sd:", 3) == 0)
        return "DSi SD card";
    if (strncmp(ds_root, "fat:", 4) == 0)
    {
        static char name[64];
        snprintf(name, sizeof(name), "Flashcart (%.40s)", io_dldi_data ? io_dldi_data->friendlyName : "DLDI");
        return name;
    }
    return "none";
}

// ---------------------------------------------------------------------------
// Repair Mode: writes
//
// Only the repair engine (repair.c) uses these, inside a journalled
// transaction that verifies every sector and rolls back on failure.

// BlocksDS 2.0.2 internals: writing through FatFs' disk_write() keeps the
// library's sector cache coherent, and f_mount() makes FatFs re-read a
// volume after its FAT or FSInfo was changed underneath it.
extern int libnds_disk_write(uint8_t pdrv, const uint8_t *buff, uint32_t sector, unsigned int count);
extern int libnds_f_getfree(const char *path, uint32_t *nclst, void **fatfs);
extern int libnds_f_mount(void *fs, const char *path, uint8_t opt);
extern void cache_sector_invalidate(uint8_t pdrv, uint32_t sector_from, uint32_t sector_to);

static int card_pdrv(void)
{
    if (strncmp(ds_root, "sd:", 3) == 0)
        return 1; // DEV_SD
    if (strncmp(ds_root, "fat:", 4) == 0)
        return 0; // DEV_DLDI
    return -1;
}

static bool card_write(void *ctx, uint32_t sector, uint32_t count, const void *buf)
{
    (void)ctx;
    int pdrv = card_pdrv();
    if (pdrv < 0)
        return false;
    const uint8_t *src = buf;
    while (count)
    {
        uint32_t n = count > BOUNCE_SECTORS ? BOUNCE_SECTORS : count;
        memcpy(ds_bounce, src, n * 512);
        if (libnds_disk_write((uint8_t)pdrv, ds_bounce, sector, n) != 0)
            return false;
        src += n * 512;
        sector += n;
        count -= n;
    }
    return true;
}

static dm_blockdev g_bd_card_rw;

const dm_blockdev *plat_bd_card_rw(void)
{
    const dm_blockdev *ro = plat_bd_card();
    if (!ro || card_pdrv() < 0)
        return NULL;
    g_bd_card_rw = *ro;
    g_bd_card_rw.write = card_write;
    return &g_bd_card_rw;
}

static void *g_card_fs;

bool plat_card_prepare(void)
{
    int pdrv = card_pdrv();
    if (pdrv < 0)
        return false;
    if (g_card_fs)
        return true;
    uint32_t ncl = 0;
    void *fs = NULL;
    if (libnds_f_getfree(pdrv == 1 ? "sd:" : "fat:", &ncl, &fs) != 0 || !fs)
        return false;
    g_card_fs = fs;
    return true;
}

void plat_card_sync(void)
{
    int pdrv = card_pdrv();
    if (pdrv < 0)
        return;
    cache_sector_invalidate((uint8_t)pdrv, 0, 0xFFFFFFFFu);
    if (g_card_fs)
        libnds_f_mount(g_card_fs, pdrv == 1 ? "sd:" : "fat:", 1);
}

bool plat_card_free(uint64_t *bytes)
{
    struct statvfs st;
    if (!ds_root[0] || statvfs(ds_root, &st) != 0)
        return false;
    *bytes = (uint64_t)st.f_bfree * (uint64_t)(st.f_frsize ? st.f_frsize : st.f_bsize);
    return true;
}

void plat_dldi(dm_dldi_info *d)
{
    memset(d, 0, sizeof(*d));
    const DLDI_INTERFACE *io = io_dldi_data;
    if (!io || !dldiIsValid(io))
        return;
    uint32_t t = (uint32_t)io->ioInterface.ioType;
    for (int i = 0; i < 4; i++)
    {
        char ch = (char)((t >> (i * 8)) & 0xFF);
        d->io_type[i] = (ch >= 0x20 && ch < 0x7F) ? ch : '?';
    }
    d->io_type[4] = 0;
    dm_strlcpy(d->name, io->friendlyName, sizeof(d->name));
    d->version = io->versionNumber;
    d->driver_size_log2 = io->driverSize;
    d->alloc_size_log2 = io->allocatedSize;
    d->features = (uint32_t)io->ioInterface.features;
    d->present = true;
}
