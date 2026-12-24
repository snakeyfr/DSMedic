// DS Medic in the simulator - the memory card: a folder on the PC for its
// files, and a disk image for its sectors.
// SPDX-License-Identifier: MIT
#include "sim.h"

#include <stdio.h>
#include <string.h>
#include <sys/statvfs.h>

char card_root[520];

const char *plat_root(void)
{
    return card_root;
}

// The simulated card is the root of both "sd:/" and "fat:/".
bool plat_self_path(char *out, size_t len)
{
    const char *a = O.self[0]         ? O.self
                    : prof_dsi_mode() ? "sd:/_nds/DSMedic.nds"
                                      : "fat:/DSMedic.nds",
               *c = strstr(a, ":/");
    int n = c ? snprintf(out, len, "%s", c + 1) : 0;
    return n > 1 && (size_t)n < len;
}

bool on_dsi_sd(void)
{
#ifdef DM_EDITION_TWL
    return prof_dsi_mode();
#else
    return prof_dsi_mode() && O.on_sd;
#endif
}

const char *plat_root_name(void)
{
    if (!card_root[0])
        return "none";
    if (on_dsi_sd())
        return "DSi SD card";
    // like the DS: the name of the card's driver
    static char name[64];
    dm_dldi_info d;
    plat_dldi(&d);
    snprintf(name, sizeof(name), "Flashcart (%.40s)", d.name);
    return name;
}

// The card is a folder on the PC, which has no such mark.
bool plat_file_hidden(const char *path)
{
    (void)path;
    return false;
}

const dm_blockdev *plat_bd_card(void)
{
    return img_card.f ? &bd_card : NULL;
}

static dm_blockdev g_bd_sd_rw;

const dm_blockdev *plat_bd_card_rw(void)
{
    if (!img_card.f)
        return NULL;
    g_bd_sd_rw = bd_card;
    g_bd_sd_rw.write = img_write;
    return &g_bd_sd_rw;
}

bool plat_card_prepare(void)
{
    return img_card.f != NULL;
}

void plat_card_sync(void)
{
}

bool plat_card_free(uint64_t *bytes)
{
    if (!card_root[0])
        return false;
    if (O.card_free_mb >= 0)
    {
        *bytes = (uint64_t)O.card_free_mb << 20;
        return true;
    }
    struct statvfs st;
    if (statvfs(O.root, &st) != 0)
        return false;
    *bytes = (uint64_t)st.f_bavail * st.f_frsize;
    return true;
}

void plat_dldi(dm_dldi_info *d)
{
    memset(d, 0, sizeof(*d));
    d->present = true;
    if (on_dsi_sd())
    {
        // the empty driver (libnds' dldi_stub.s), unless --dldi says that a flashcart is inserted too
        dm_strlcpy(d->name, "Default (No interface)", sizeof(d->name));
        memcpy(d->io_type, "DLDI", 4);
    }
    else
    {
#ifdef DM_EDITION_DSPICO
        dm_strlcpy(d->name, "DSpico", sizeof(d->name));
        memcpy(d->io_type, "PICO", 4);
#else
        dm_strlcpy(d->name, "R4i-SDHC (r4isdhc.com)", sizeof(d->name));
        memcpy(d->io_type, "R4IS", 4);
#endif
        d->features = 0x23;
    }
    if (O.dldi_name[0])
    {
        dm_strlcpy(d->name, O.dldi_name, sizeof(d->name));
        memcpy(d->io_type, O.dldi_io, 4);
        d->features = (uint32_t)O.dldi_features;
    }
    d->driver_size_log2 = 0x0E;
    d->alloc_size_log2 = 0x0F;
    d->version = 1;
}
