// DS Medic - flashcarts: which card DS Medic runs from, what it can do.
//
// The models come from the DLDI drivers in the DS-Homebrew DLDI collection
// (io type and name of each driver, https://github.com/DS-Homebrew/DLDI).
// Several cards share a driver: those
// are listed together. A card that is not listed still works: DS Medic then
// goes by what its driver says it can do.
// SPDX-License-Identifier: MIT
#include "flashcart.h"
#include "lang.h"

#include <ctype.h>
#include <stdio.h>
#include <string.h>
#include <strings.h>

#define F_DSI DM_FC_DSI_MODE
#define F_S2 DM_FC_SLOT2
#define F_FL DM_FC_FLASH

static const dm_fc_model k_models[] = {
    // slot-1 cards
    { "DSpico", "PICO", NULL, "Pico Launcher", "/_picoboot.nds|/_pico/", F_DSI },
    { "Original R4 / M3 Simply", "R4TF", NULL, "R4 kernel or YSMenu", "/_DS_MENU.DAT|/_system_/|/TTMenu/", 0 },
    { "R4iDSN", "R4i |R4iG", NULL, "R4iDSN kernel", "/_DS_MENU.DAT", 0 },
    { "R4i (r4i.cn)", "R4iH", NULL, NULL, "/_DS_MENU.DAT", 0 },
    { "R4DS Pro", "R4DS", NULL, NULL, "/_DS_MENU.DAT", 0 },
    { "Acekard RPG", "RPGS", "rpg", "AKAIO or Wood RPG", "/__aio/|/__rpg/|/akmenu4.nds", 0 },
    { "Acekard 2 / 2i (or a clone)", "RPGS", NULL, "AKAIO or Wood R4", "/__aio/|/__rpg/|/akmenu4.nds|/_DS_MENU.DAT",
      0 },
    { "Acekard+", "ACEK", NULL, NULL, NULL, 0 },
    { "Ace3DS+ (or a clone)", "ACEP", NULL, "Wood R4 or its own menu", "/_DS_MENU.DAT|/__rpg/", 0 },
    { "R4iTT (DSTT clone)", "TTIO", "r4itt", "YSMenu or the TT menu", "/_DS_MENU.DAT|/TTMenu.dat|/TTMenu/", 0 },
    { "DSTT (or a clone)", "TTIO", NULL, "YSMenu or the TT menu", "/TTMenu.dat|/TTMenu/|/_DS_MENU.DAT", 0 },
    { "SuperCard DSONE", "SCDS", NULL, NULL, NULL, 0 },
    { "SuperCard DSTWO", "DSI2", NULL, "DSTWO menu", "/_dstwo/|/_dstwoplug/", 0 },
    { "EZ-Flash Vi", "EZ5i", NULL, NULL, NULL, 0 },
    { "EZ-Flash V", "EZ5H|EZ5S", NULL, NULL, NULL, 0 },
    { "EZ-Flash Parallel", "EZ5N", NULL, NULL, NULL, 0 },
    { "M3i Zero (GMP-Z003)", "G003", NULL, "M3 Sakura", "/_system_/", 0 },
    { "M3 DS Real / M3i Zero", "M3DS", NULL, "M3 Sakura or Touchpod", "/_system_/|/SYSTEM/", 0 },
    { "iSmart Premium", "Mati", NULL, NULL, NULL, 0 },
    { "iTouch DS", "iTDS", NULL, NULL, NULL, 0 },
    { "CycloDS Evolution / iEvolution", "CEVO", NULL, NULL, NULL, 0 },
    { "CycloDS", "CYDS", NULL, NULL, NULL, 0 },
    { "Datel Games 'n' Music", "GMTF", NULL, NULL, NULL, 0 },
    { "DSLink", "DLMS", NULL, NULL, NULL, 0 },
    { "iPlayer", "IPLY", NULL, NULL, NULL, 0 },
    { "EDGE", "EDGE", NULL, NULL, NULL, 0 },
    { "Stargate 3DS", "SG3D", NULL, NULL, NULL, 0 },
    { "Amaze3DS", "maze", NULL, NULL, NULL, 0 },
    { "DEMON", "DEMO", NULL, NULL, NULL, 0 },
    { "G6 DS Real / G6 Lite", "g6fl", NULL, NULL, NULL, 0 },
    { "Ninjapass X9", "X9SD", NULL, NULL, NULL, 0 },
    { "Ninja DS", "NJSD", NULL, NULL, NULL, 0 },
    { "Neoflash MK2 / MK3", "NMMC", NULL, NULL, NULL, 0 },
    { "Neoflash MK5", "MK5N", NULL, NULL, NULL, F_FL },
    { "Neoflash MK6", "NMK6", NULL, NULL, NULL, 0 },
    { "Acekard RPG (built-in flash)", "RPGN", NULL, "AKAIO or Wood RPG", "/__aio/|/__rpg/|/akmenu4.nds", F_FL },
    { "M-Kit / N-Card (built-in flash)", "NRIO", NULL, NULL, NULL, F_FL },
    { "DS-Xtreme", "DSX ", NULL, NULL, NULL, F_FL },
    // slot-2 (GBA slot) devices
    { "SuperCard (slot-2)", "SCSD|SCCF|SCRB|SCLT", NULL, NULL, NULL, F_S2 },
    { "M3 Adapter (slot-2)", "M3SD|M3CF", NULL, NULL, NULL, F_S2 },
    { "GBA Movie Player", "MPCF|MPSD", NULL, NULL, NULL, F_S2 },
    { "EZ-Flash IV / 3-in-1", "EZSD", NULL, NULL, NULL, F_S2 },
    { "Ewin2", "EWSD", NULL, NULL, NULL, F_S2 },
    { "Max Media Dock", "MMCF", NULL, NULL, NULL, F_S2 },
    { "Neo2", "nsd2", NULL, NULL, NULL, F_S2 },
};

const dm_fc_model *dm_fc_models(int *count)
{
    *count = (int)DM_ARRAY_LEN(k_models);
    return k_models;
}

// Is word (up to '|' or the end) one of the '|'-separated items of list?
static bool list_has(const char *list, const char *word, size_t wlen, bool exact_case)
{
    if (!list)
        return false;
    for (const char *p = list; *p;)
    {
        const char *e = strchr(p, '|');
        size_t n = e ? (size_t)(e - p) : strlen(p);
        if (n == wlen && (exact_case ? !memcmp(p, word, n) : !strncasecmp(p, word, n)))
            return true;
        p += n + (e ? 1 : 0);
    }
    return false;
}

// Does the (lowercase) name contain one of the '|'-separated parts?
static bool name_has(const char *lower, const char *parts)
{
    char part[32];
    for (const char *p = parts; *p;)
    {
        const char *e = strchr(p, '|');
        size_t n = e ? (size_t)(e - p) : strlen(p);
        if (n > 0 && n < sizeof(part))
        {
            memcpy(part, p, n);
            part[n] = 0;
            if (strstr(lower, part))
                return true;
        }
        p += n + (e ? 1 : 0);
    }
    return false;
}

void dm_flashcart_identify(const dm_dldi_info *d, bool from_sd, dm_flashcart *fc)
{
    memset(fc, 0, sizeof(*fc));
    if (!d || !d->present || from_sd)
        return;
    fc->present = true;
    dm_strlcpy(fc->driver, d->name, sizeof(fc->driver));
    memcpy(fc->io, d->io_type, 4);
    fc->io[4] = 0;
    fc->patched = dm_dldi_patched(d);
    fc->can_read = fc->patched && (d->features & 0x01);
    fc->can_write = fc->patched && (d->features & 0x02);
    char lower[48];
    size_t i;
    for (i = 0; i + 1 < sizeof(lower) && d->name[i]; i++)
        lower[i] = (char)tolower((unsigned char)d->name[i]);
    lower[i] = 0;
    for (size_t m = 0; m < DM_ARRAY_LEN(k_models) && fc->patched; m++)
    {
        const dm_fc_model *md = &k_models[m];
        if (!list_has(md->io, fc->io, 4, true))
            continue;
        if (md->match && !name_has(lower, md->match))
            continue;
        fc->model = md;
        break;
    }
    dm_strlcpy(fc->name, fc->model ? fc->model->name : (fc->driver[0] ? fc->driver : "Unknown card"),
               sizeof(fc->name));
    // the driver's own slot bits win: some models came in both kinds
    if (d->features & 0x30)
        fc->slot2 = (d->features & 0x10) && !(d->features & 0x20);
    else
        fc->slot2 = fc->model && (fc->model->caps & DM_FC_SLOT2);
    fc->dsi_mode = fc->model && (fc->model->caps & DM_FC_DSI_MODE);
}

bool dm_flashcart_cannot(const dm_flashcart *fc, dm_fc_need need, bool dsi, bool dsi_mode_now, char *why, size_t len)
{
    why[0] = 0;
    switch (need)
    {
    case DM_NEED_WRITE:
        if (!fc->present || fc->can_write)
            return false;
        if (!fc->patched)
            phrase(why, len,
                   "No card driver (DLDI) was patched into DS Medic, so it can't use the card. Start DS Medic from "
                   "your card's menu, which patches the driver, or patch it with dlditool.");
        else
            phrase(why, len,
                   "The driver of your %s (%s) can only read, so DS Medic can't save reports, settings or repairs "
                   "on the card. Use a supported card: one whose driver can write, like a DSpico, Acekard 2i, "
                   "DSTT or R4 with an up-to-date driver.",
                   fc->name, fc->driver);
        return true;
    case DM_NEED_DSI:
        if (dsi_mode_now)
            return false;
        if (!dsi)
            phrase(why, len, "A DS and a DS Lite have no NAND, cameras or SD card slot: only a DSi has them.");
        else if (fc->ds_only)
            phrase(why, len,
                   "This is the Flashcart build of DS Medic: it leaves out the DSi's NAND, cameras and SD slot. "
                   "Use %s.",
                   fc->dsi_mode ? "the DSpico build: with it, your card can reach them too"
                                : "a supported card: the DSi's SD card with DS Medic's TWiLight Menu++ build, or a "
                                  "DSpico with its DSpico build");
        else if (!fc->present)
            phrase(why, len,
                   "DS Medic was started in DS mode, so the DSi's NAND, cameras and SD slot are switched off. "
                   "Set it to run in DSi mode in TWiLight Menu++'s game settings and start it again.");
        else if (fc->dsi_mode)
            phrase(why, len,
                   "DS Medic was started in DS mode, so the DSi's NAND, cameras and SD slot are switched off. "
                   "Your %s can start apps in DSi mode: start DS Medic from its menu again in DSi mode.",
                   fc->name);
        else
            phrase(why, len,
                   "Not possible on your %s: DS Medic was started in DS mode, the only mode of most flashcarts, "
                   "and there the DSi's NAND, cameras and SD slot are switched off. Use a supported card: a DSpico "
                   "(starts apps in DSi mode), or DS Medic's TWiLight Menu++ build from the DSi's SD card.",
                   fc->name);
        return true;
    case DM_NEED_SLOT2:
        if (dsi)
        {
            phrase(why, len, "A DSi has no GBA slot.");
            return true;
        }
        if (!fc->present || !fc->slot2)
            return false;
        phrase(why, len,
               "Your %s sits in the GBA slot and DS Medic runs from it, so the slot can't be tested. Use a "
               "supported card: a flashcart for the DS game card slot (slot-1), like a DSpico, Acekard 2i or "
               "DSTT.",
               fc->name);
        return true;
    }
    return false;
}

static bool vfs_has(const dm_vfs *fs, const char *path, bool want_dir)
{
    uint32_t size;
    bool dir = false;
    return fs && fs->stat(fs->ctx, path, &size, &dir) && dir == want_dir;
}

void dm_flashcart_check(const dm_flashcart *fc, const dm_vfs *fs, bool dsi, bool dsi_mode_now, dm_section *s)
{
    sec_head(s, "Your flashcart");
    if (!fc->present)
    {
        sec_kv(s, ST_NONE, "Flashcart", "not used (DS Medic runs from the console's own SD card)");
        return;
    }
    sec_kv(s, ST_NONE, "Card", "%s%s", fc->name, fc->model ? "" : " (not in DS Medic's list)");
    sec_kv(s, ST_NONE, "Driver", "%s ('%s')", fc->driver[0] ? fc->driver : "(no name)", fc->io);
    if (fc->model && fc->model->menu)
        sec_kv(s, ST_NONE, "Usual menu", "%s", fc->model->menu);
    if (!fc->patched)
    {
        char why[320];
        dm_flashcart_cannot(fc, DM_NEED_WRITE, dsi, dsi_mode_now, why, sizeof(why));
        sec_fail(s, 40, "No card driver in DS Medic");
        sec_note(s, "%s", why);
        return;
    }
    if (!fc->can_read)
        sec_fail(s, 30, "The card driver can't read the card");
    if (fc->model && fc->model->files && fs)
    {
        char found[160] = "";
        const char *p = fc->model->files;
        while (*p)
        {
            const char *e = strchr(p, '|');
            size_t n = e ? (size_t)(e - p) : strlen(p);
            char path[40];
            if (n > 0 && n < sizeof(path))
            {
                memcpy(path, p, n);
                path[n] = 0;
                bool dir = path[n - 1] == '/';
                if (dir)
                    path[n - 1] = 0;
                if (vfs_has(fs, path, dir))
                {
                    size_t fl = strlen(found);
                    snprintf(found + fl, sizeof(found) - fl, "%s%s%s", fl ? ", " : "", path + 1, dir ? "/" : "");
                }
            }
            p += n + (e ? 1 : 0);
        }
        if (found[0])
            sec_kv(s, ST_NONE, "Menu files", "%s", found);
        else
            sec_info(s, "None of the usual %s menu files are in the card's root (it may run another menu)",
                     fc->model->name);
    }

    sec_head(s, "What works with this card");
    char why[320];
    sec_kv(s, fc->can_read ? ST_PASS : ST_FAIL, "Health checks", fc->can_read ? "yes" : "no (can't read the card)");
    if (dm_flashcart_cannot(fc, DM_NEED_WRITE, dsi, dsi_mode_now, why, sizeof(why)))
    {
        sec_warn(s, 10, "Reports and repairs: not possible on this card");
        sec_note(s, "%s", why);
    }
    else
        sec_kv(s, ST_PASS, "Reports, repairs", "yes (the driver can write)");
    if (!dsi)
        sec_kv(s, ST_NONE, "NAND, cameras", "not on a DS / DS Lite");
    else if (dm_flashcart_cannot(fc, DM_NEED_DSI, dsi, dsi_mode_now, why, sizeof(why)))
    {
        sec_info(s, fc->ds_only ? "NAND and cameras: not in this build" : "NAND and cameras: not possible on this start");
        sec_note(s, "%s", why);
    }
    else
        sec_kv(s, ST_PASS, "NAND, cameras", "yes (DSi mode)");
    if (dsi)
        sec_kv(s, ST_NONE, "GBA slot", "not on a DSi");
    else if (dm_flashcart_cannot(fc, DM_NEED_SLOT2, dsi, dsi_mode_now, why, sizeof(why)))
    {
        sec_info(s, "GBA slot test: not possible with this card");
        sec_note(s, "%s", why);
    }
    else
        sec_kv(s, ST_PASS, "GBA slot test", "yes");
    if (fc->model && (fc->model->caps & DM_FC_FLASH))
        sec_info(s, "This card stores files on built-in flash: the SD card checks test that flash");
    if (fc->ds_only && fc->dsi_mode && !dsi)
        sec_info(s, "Your %s has its own build of DS Medic: it checks the card's menu files too", fc->name);
}
