// DS Medic - Repair Mode.
//
// Turns the results of the checks into a list of problems. Each problem has
// either a repair or, when software cannot fix it, advice.
//
// A repair always goes the same way:
//   1. the problem and the planned repair are explained;
//   2. a warning has to be accepted: for the NAND and the firmware it says
//      that DS Medic is NOT responsible for damage and needs L+R+A;
//   3. a backup: NAND repairs need a verified NAND backup of this console,
//      firmware repairs save a copy of the flash first;
//   4. the repair is planned on a fresh read of the device and confirmed once
//      more with its size;
//   5. it is written by the repair engine (repair.c): the original data goes
//      into an undo journal first, every sector is read back, and a failed
//      write puts everything back how it was;
//   6. the result is checked again from scratch, and undone if the check
//      fails.
// SPDX-License-Identifier: MIT
#include "app.h"
#include "plain.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "fatfix.h"
#include "hash.h"

typedef enum
{
    // repairs
    FX_NAND_FATSYNC = 0,
    FX_NAND_PHOTO_FATSYNC,
    FX_NAND_TWIN,
    FX_CARD_FATSYNC,
    FX_CARD_DIRTY,
    FX_CARD_FSINFO,
    FX_CARD_BACKUPBOOT,
    FX_CARD_LOST,
    FX_FW_USERCOPY,
    FX_CLOCK,
    FX_PIXELS,
    FX_CARD_JUNK, // macOS junk files: moved to DSMedic/Junk
    FX_CARD_FILES, // missing or damaged menu/loader files: new copies from the DS Medic server
    FX_REPAIR_END, // the kinds above are repairs
    // other entries
    FX_TIP,
    FX_DONE, // repaired in this session
    FX_TOOL_PIXELS,
    FX_TOOL_BACKUP,
    FX_TOOL_ONLINE,
    FX_TOOL_INSTALL,
    FX_TOOL_RECHECK,
    FX_TOOL_LOG,
} fx_kind;

typedef struct
{
    fx_kind kind;
    dm_status st; // severity (ST_NONE for tools)
    int sec;      // section the problem came from, -1 = none
    int order;    // list group
    char title[96];
    char problem[288];
    char plan[DM_FIX_TEXT + 7]; // repair: what DS Medic will do; tip: the advice
    char head[DM_FIX_TITLE];    // tip: the advice's title from the fixes list
    const char *path, *twin;
} fx_item;

#define FX_MAX 48
#define FX_HIST 12

static fx_item g_fx[FX_MAX];
static int g_nfx;
static fx_item g_hist[FX_HIST]; // repairs made in this session
static int g_nhist;
static bool g_pixels_fixed; // the user said a stuck pixel recovered

// ---------------------------------------------------------------------------
// building the list

// Report lines a repair already stands for, so no tip repeats them.
static struct
{
    int sec;
    char needle[48];
} g_cov[40];
static int g_ncov;

static void cover(int sec, const char *needle)
{
    if (g_ncov < (int)DM_ARRAY_LEN(g_cov))
    {
        g_cov[g_ncov].sec = sec;
        dm_strlcpy(g_cov[g_ncov].needle, needle, sizeof(g_cov[0].needle));
        g_ncov++;
    }
}

static bool covered(int sec, const char *text)
{
    for (int i = 0; i < g_ncov; i++)
        if (g_cov[i].sec == sec && strstr(text, g_cov[i].needle))
            return true;
    return false;
}

static fx_item *fx_add(fx_kind k, dm_status st, int sec, const char *title)
{
    static fx_item spare;
    fx_item *it = g_nfx < FX_MAX ? &g_fx[g_nfx++] : &spare;
    memset(it, 0, sizeof(*it));
    it->kind = k;
    it->st = st;
    it->sec = sec;
    dm_strlcpy(it->title, title, sizeof(it->title));
    if (k < FX_REPAIR_END)
        it->order = st == ST_FAIL ? 0 : 1;
    else if (k == FX_TIP)
        it->order = st == ST_FAIL ? 2 : 3;
    else if (k == FX_DONE)
        it->order = 4;
    else
        it->order = 5;
    return it;
}

static const char *short_name(const char *path)
{
    const char *s = strrchr(path, '/');
    return s ? s + 1 : path;
}

static void build_nand(void)
{
    dm_nand *n = A.nand;
    bool rw = !A.con.is_3ds && !n->is_3ds && n->mbr_layout_ok;
    const char *no_rw = A.con.is_3ds || n->is_3ds
                            ? "On a 3DS, repair the DSi part of the NAND from the 3DS side (for example with "
                              "GodMode9) instead."
                            : "The NAND's partition layout is unusual, so DS Medic does not write to it. Ask for "
                              "help with your DS Medic report.";
    if (n->main_rc == DM_FAT_OK && n->main_fatdiff > 0)
    {
        cover(SEC_NAND, "FAT copies differ in");
        fx_item *it = fx_add(rw ? FX_NAND_FATSYNC : FX_TIP, ST_WARN, SEC_NAND, "NAND: FAT copies differ");
        snprintf(it->problem, sizeof(it->problem),
                 "The two copies of the file allocation table (FAT) on the NAND's system partition differ in %ld "
                 "sector(s). The DSi uses the first copy; if that one is damaged, files can be damaged too.",
                 (long)n->main_fatdiff);
        if (rw)
            snprintf(it->plan, sizeof(it->plan),
                     "Check the system partition through each FAT copy, keep the copy that gives the more "
                     "consistent file system (the first one when they are equally good) and copy it over the other "
                     "copy. No file is changed.");
        else
            dm_strlcpy(it->plan, no_rw, sizeof(it->plan));
    }
    if (n->photo_rc == DM_FAT_OK && n->photo_fatdiff > 0)
    {
        cover(SEC_NAND, "Photo FAT copies differ");
        fx_item *it =
            fx_add(rw ? FX_NAND_PHOTO_FATSYNC : FX_TIP, ST_WARN, SEC_NAND, "NAND photo area: FAT copies differ");
        snprintf(it->problem, sizeof(it->problem),
                 "The two FAT copies of the NAND's photo partition differ in %ld sector(s). Photos saved there could "
                 "be damaged.",
                 (long)n->photo_fatdiff);
        if (rw)
            dm_strlcpy(it->plan,
                       "Check the photo partition through each FAT copy, keep the better copy (the first one when "
                       "they are equally good) and copy it over the other one. No photo is changed.",
                       sizeof(it->plan));
        else
            dm_strlcpy(it->plan, no_rw, sizeof(it->plan));
    }
    for (int i = 0; i < n->nsys; i++)
    {
        const dm_sysfile *f = &n->sys[i];
        if (!f->required || (f->present && !f->blank))
            continue;
        char needle[64];
        snprintf(needle, sizeof(needle), "%s%s", f->present ? "Blank/erased: " : "Missing: ", f->path);
        cover(SEC_NAND, needle);
        const char *twin = NULL;
        if (strcmp(f->path, "/shared1/TWLCFG0.dat") == 0)
            twin = "/shared1/TWLCFG1.dat";
        else if (strcmp(f->path, "/shared1/TWLCFG1.dat") == 0)
            twin = "/shared1/TWLCFG0.dat";
        bool twin_ok = false;
        for (int j = 0; twin && j < n->nsys; j++)
            if (strcmp(n->sys[j].path, twin) == 0)
                twin_ok = n->sys[j].present && !n->sys[j].blank;
        char title[48];
        snprintf(title, sizeof(title), "NAND: %s %s", short_name(f->path), f->present ? "blank" : "missing");
        if (twin && twin_ok && rw && n->main_rc == DM_FAT_OK)
        {
            fx_item *it = fx_add(FX_NAND_TWIN, ST_FAIL, SEC_NAND, title);
            it->path = f->path;
            it->twin = twin;
            snprintf(it->problem, sizeof(it->problem),
                     "%s is %s. The DSi keeps its settings in two copies (TWLCFG0 and TWLCFG1.dat). With only "
                     "one good copy left, more damage could reset them or stop the console from starting.",
                     f->path, f->present ? "blank (erased)" : "missing");
            snprintf(it->plan, sizeof(it->plan),
                     "%s the file from its good twin %s: %s. Nothing else on the NAND is changed.",
                     f->present ? "Rebuild" : "Recreate", short_name(twin),
                     f->present ? "its contents are replaced with a copy of the twin, in the same place"
                                : "a new file is made in /shared1 with the twin's contents");
        }
        else
        {
            fx_item *it = fx_add(FX_TIP, ST_FAIL, SEC_NAND, title);
            snprintf(it->problem, sizeof(it->problem),
                     "The essential system file %s is %s. The console may not start, or may lose settings.", f->path,
                     f->present ? "blank (erased)" : "missing");
            if (twin && !twin_ok)
                dm_strlcpy(it->plan,
                           "Both settings files are damaged, so there is no good copy to rebuild them from. Restore "
                           "a NAND backup made before the problem (for example with SafeNANDManager), or ask for help "
                           "with your DS Medic report.",
                           sizeof(it->plan));
            else if (twin)
                dm_strlcpy(it->plan, no_rw, sizeof(it->plan));
            else
                dm_strlcpy(it->plan,
                           "This file is unique to each console, so DS Medic cannot rebuild it. Restore a NAND backup "
                           "made before the problem (for example with SafeNANDManager), or ask for help with your DS "
                           "Medic report.",
                           sizeof(it->plan));
        }
    }
}

static void build_card(void)
{
    dm_storage *st = A.stor;
    const char *dev = app_on_dsi_sd() ? "SD card" : "Card";
    char title[48];
    if (st->fatdiff > 0)
    {
        cover(SEC_STORAGE, "FAT copies differ in");
        snprintf(title, sizeof(title), "%s: FAT copies differ", dev);
        fx_item *it = fx_add(FX_CARD_FATSYNC, ST_WARN, SEC_STORAGE, title);
        snprintf(it->problem, sizeof(it->problem),
                 "The two copies of the file allocation table (FAT) differ in %ld sector(s). Usually left behind "
                 "when the card was removed or the power was lost while writing.",
                 (long)st->fatdiff);
        dm_strlcpy(it->plan,
                   "Check the card through each FAT copy, keep the copy that gives the more consistent file system "
                   "(the first one when they are equally good) and copy it over the other one. No file is changed.",
                   sizeof(it->plan));
    }
    if (st->dirty_known && !st->clean)
    {
        cover(SEC_STORAGE, "not safely removed");
        snprintf(title, sizeof(title), "%s: not safely removed", dev);
        fx_item *it = fx_add(FX_CARD_DIRTY, ST_WARN, SEC_STORAGE, title);
        dm_strlcpy(it->problem,
                   "The card is marked as not safely removed (its \"dirty\" flag is set), so PCs ask to scan it. "
                   "The flag stays set until the file system is checked.",
                   sizeof(it->problem));
        dm_strlcpy(it->plan,
                   "Check the whole file system first. Only if it has no errors, mark the card as cleanly removed "
                   "(one bit in each FAT copy). The separate \"disk errors\" flag is left alone.",
                   sizeof(it->plan));
    }
    if (st->v.type == DM_FS_FAT32 && st->fsi_ok && !st->fsi.sig_ok)
    {
        cover(SEC_STORAGE, "FSInfo sector damaged");
        snprintf(title, sizeof(title), "%s: FSInfo damaged", dev);
        fx_item *it = fx_add(FX_CARD_FSINFO, ST_WARN, SEC_STORAGE, title);
        dm_strlcpy(it->problem,
                   "The FSInfo sector (where FAT32 keeps the free space count) has a bad signature, so devices "
                   "have to count the free space themselves and may report it wrongly.",
                   sizeof(it->problem));
        dm_strlcpy(it->plan,
                   "Count the free clusters and write a new FSInfo sector with the correct signatures and count. "
                   "Nothing else is changed.",
                   sizeof(it->plan));
    }
    if (st->v.type == DM_FS_FAT32 && st->backup_ok == 0)
    {
        cover(SEC_STORAGE, "Backup boot sector differs");
        snprintf(title, sizeof(title), "%s: backup boot sector", dev);
        fx_item *it = fx_add(FX_CARD_BACKUPBOOT, ST_WARN, SEC_STORAGE, title);
        dm_strlcpy(it->problem,
                   "The backup copy of the boot sector differs from the boot sector in use. Disk tools use the "
                   "backup to rescue a card whose boot sector is damaged.",
                   sizeof(it->problem));
        dm_strlcpy(it->plan,
                   "Copy the boot sector in use (which works, since the card is readable) over the backup copy. The "
                   "boot sector in use is not changed.",
                   sizeof(it->plan));
    }
    if (st->chk_ran && st->chk.lost_clusters && dm_chk_errors(&st->chk) == 0 && !st->chk.truncated)
    {
        cover(SEC_STORAGE, "lost cluster(s)");
        snprintf(title, sizeof(title), "%s: lost clusters", dev);
        fx_item *it = fx_add(FX_CARD_LOST, ST_WARN, SEC_STORAGE, title);
        char a[16];
        dm_fmt_size(a, sizeof(a), (uint64_t)st->chk.lost_clusters * st->v.cluster_bytes);
        snprintf(it->problem, sizeof(it->problem),
                 "%lu cluster(s) (%s) are marked as used but belong to no file or folder. They are left behind by "
                 "crashes or power loss and waste space.",
                 (unsigned long)st->chk.lost_clusters, a);
        dm_strlcpy(it->plan,
                   "Check the whole card again, then mark the lost clusters as free in both FAT copies (and update "
                   "the free space count). No file or folder is changed.",
                   sizeof(it->plan));
    }
}

static void build_junk(void)
{
    const dm_junkscan *j = &A.junk;
    cover(SEC_STORAGE, "macOS junk files");
    fx_item *it = fx_add(FX_CARD_JUNK, ST_WARN, SEC_STORAGE,
                         app_on_dsi_sd() ? "SD card: macOS junk files" : "Card: macOS junk files");
    if (j->dirs)
        snprintf(it->problem, sizeof(it->problem),
                 "A Mac left %lu hidden file(s) and %lu folder(s) on the card (._ files, .DS_Store, Trash and "
                 "Spotlight folders). Some menus list them as games that do not start.",
                 (unsigned long)j->files, (unsigned long)j->dirs);
    else
        snprintf(it->problem, sizeof(it->problem),
                 "A Mac left %lu hidden file(s) on the card: ._ files and .DS_Store files. Some menus list them as "
                 "games that do not start, and each takes up a whole cluster.",
                 (unsigned long)j->files);
    dm_strlcpy(it->plan,
               "Move them into the folder DSMedic/Junk on the card, with a list (list.txt) of where each one was. "
               "Nothing is deleted: delete the folder from a PC once you are sure, or move a file back.",
               sizeof(it->plan));
}

// Missing or damaged menu and loader files (the Setup Check). With a DS Medic
// server set up they become one repair: new copies from its tools list.
#define FILE_LINES 8
static char g_file_lines[FILE_LINES][96];
static int g_nfile;

static bool file_problem(const char *text)
{
    return strstr(text, " missing (") || strstr(text, " is damaged") || strstr(text, " is truncated") ||
           strstr(text, " looks truncated") || strstr(text, "nds-bootstrap not found") ||
           strstr(text, "folder missing");
}

static void build_files(void)
{
    const dm_section *s = &A.sec[SEC_SETUP];
    g_nfile = 0;
    bool fail = false;
    for (int i = 0; i < s->nlines && g_nfile < FILE_LINES; i++)
    {
        const dm_line *l = &s->lines[i];
        if (l->kind != LN_TEXT || (l->status != ST_WARN && l->status != ST_FAIL) || !file_problem(l->text))
            continue;
        dm_strlcpy(g_file_lines[g_nfile++], l->text, sizeof(g_file_lines[0]));
        fail |= l->status == ST_FAIL;
    }
    app_server_info srv;
    char why[200];
    if (!g_nfile || !app_server(&srv, why, sizeof(why)))
        return; // without a server they stay tips
    for (int i = 0; i < g_nfile; i++)
        cover(SEC_SETUP, g_file_lines[i]);
    fx_item *it = fx_add(FX_CARD_FILES, fail ? ST_FAIL : ST_WARN, SEC_SETUP,
                         app_on_dsi_sd() ? "SD card: missing or damaged files" : "Card: missing or damaged files");
    size_t w = (size_t)snprintf(it->problem, sizeof(it->problem), "The Setup Check found %d file problem%s:", g_nfile,
                                g_nfile == 1 ? "" : "s");
    for (int i = 0; i < g_nfile && w < sizeof(it->problem); i++)
        w += (size_t)snprintf(it->problem + w, sizeof(it->problem) - w, "%s %s", i ? ";" : "", g_file_lines[i]);
    dm_strlcpy(it->plan,
               "Get new copies from the DS Medic server: its tools list says which file fixes which problem. Each "
               "download is checked (size and SHA-1) before it goes on the card, an old copy is kept as .bak, and "
               "the new file is read back.",
               sizeof(it->plan));
}

static void build_firmware(void)
{
    const dm_fw_info *fi = &A.fwi;
    if (!(fi->active >= 0 && fi->copy[0].crc_ok != fi->copy[1].crc_ok))
        return;
    cover(SEC_FIRMWARE, "One settings copy is damaged");
    int bad = fi->copy[0].crc_ok ? 1 : 0;
    fx_item *it = fx_add(A.con.is_3ds ? FX_TIP : FX_FW_USERCOPY, ST_WARN, SEC_FIRMWARE, "Firmware: settings copy damaged");
    snprintf(it->problem, sizeof(it->problem),
             "Settings copy %c of 2 in the firmware has a bad checksum. The console uses the good copy, but if that "
             "one were damaged too, your user name, language and calibration would be lost.",
             bad ? 'B' : 'A');
    if (A.con.is_3ds)
        dm_strlcpy(it->plan, "Open System Settings in DS mode and save the settings again: this rewrites the copies.",
                   sizeof(it->plan));
    else
        snprintf(it->plan, sizeof(it->plan),
                 "Save a backup of the whole firmware on the card, then copy the good settings copy (%c) over the "
                 "damaged one: one 256-byte block at the end of the flash. The firmware code and the good copy are "
                 "never written.",
                 bad ? 'A' : 'B');
}

static int build_year(void)
{
    return atoi(__DATE__ + 7);
}

static void build_clock(void)
{
    const dm_rtc_sample *a = &A.rtc_a;
    dm_datetime d;
    bool valid = dm_rtc_to_datetime(a, &d);
    char what[220] = "";
    dm_status st = ST_WARN;
    size_t w = 0;
#define ADD(...) w += (size_t)snprintf(what + w, w < sizeof(what) ? sizeof(what) - w : 0, __VA_ARGS__)
    if (!valid)
    {
        ADD("The clock holds an invalid date. ");
        st = ST_FAIL;
        cover(SEC_CLOCK, "RTC holds an invalid");
    }
    else if (d.year == 2000 && d.mon == 1 && d.day == 1)
    {
        ADD("The clock was reset to 2000-01-01 (it lost power). ");
        cover(SEC_CLOCK, "reset value (2000-01-01)");
    }
    else if (d.year < build_year() - 1)
    {
        ADD("The clock's year (%d) is too early. ", d.year);
        cover(SEC_CLOCK, "looks too early");
    }
    if (a->stat1 & 0x80)
    {
        ADD("The power-loss flag is set. ");
        cover(SEC_CLOCK, "Power-loss flag");
    }
    if (a->stat1 & 0x40)
    {
        ADD("The low-voltage flag is set. ");
        cover(SEC_CLOCK, "Low-voltage flag");
    }
    if (a->stat2 & 0x80)
    {
        ADD("The clock chip's test mode is on. ");
        cover(SEC_CLOCK, "RTC test mode bit");
    }
#undef ADD
    if (!what[0])
        return;
    fx_item *it = fx_add(FX_CLOCK, st, SEC_CLOCK, "Clock: wrong or reset");
    snprintf(it->problem, sizeof(it->problem), "%sGames and the System Menu use this clock.", what);
    dm_strlcpy(it->plan,
               "You choose the date and time on the next screen. DS Medic then sets the clock (24-hour mode), clears "
               "the power-loss flags and turns test mode off, reads it back and checks that it keeps counting. If "
               "it does not, the old settings are put back.",
               sizeof(it->plan));
}

static void build_tips(void)
{
    for (int s = 0; s < SEC_COUNT; s++)
    {
        const dm_section *sec = &A.sec[s];
        if (!sec->ran)
            continue;
        for (int i = 0; i < sec->nlines && g_nfx < FX_MAX - 18; i++)
        {
            const dm_line *l = &sec->lines[i];
            if (l->kind != LN_TEXT || (l->status != ST_WARN && l->status != ST_FAIL) || covered(s, l->text))
                continue;
            fx_item *it = fx_add(FX_TIP, (dm_status)l->status, s, l->text);
            size_t w = (size_t)snprintf(it->problem, sizeof(it->problem), "%s: %s.", sec->title, l->text);
            for (int j = i + 1; j < sec->nlines && sec->lines[j].kind == LN_NOTE && w < sizeof(it->problem); j++)
                w += (size_t)snprintf(it->problem + w, sizeof(it->problem) - w, " %s", sec->lines[j].text);
            // the advice comes from the fixes list (built in, or downloaded with "Check online for fixes")
            const dm_fix *f = fixes_for(s, (dm_status)l->status, l->text);
            if (f)
            {
                dm_strlcpy(it->head, f->title, sizeof(it->head));
                dm_strlcpy(it->plan, f->text, sizeof(it->plan));
            }
            else
                dm_strlcpy(it->plan, "Ask for help with your DS Medic report.", sizeof(it->plan));
        }
    }
}

static void build_tools(bool pixel_problem)
{
    fx_item *it;
    if (!pixel_problem)
    {
        it = fx_add(FX_TOOL_PIXELS, ST_NONE, SEC_DISPLAY, "Stuck Pixel Fixer");
        dm_strlcpy(it->plan,
                   "Flashes quickly changing colours over a stuck pixel (one that stays lit in one colour), which can "
                   "get it working again. Has a photosensitivity warning. Nothing on the console is changed.",
                   sizeof(it->plan));
    }
    if (app_dsi() && !A.con.is_3ds && plat_bd_nand())
    {
        it = fx_add(FX_TOOL_BACKUP, ST_NONE, SEC_NAND, "Make a NAND backup");
        dm_strlcpy(it->plan,
                   "Saves a complete copy of the NAND (about 240 MB) in DSMedic on the card and reads it back to "
                   "check it. Keep it on a PC: it can bring back a console whose NAND gets damaged.",
                   sizeof(it->plan));
    }
    it = fx_add(FX_TOOL_ONLINE, ST_NONE, -1, "Check online for fixes");
    char d[160];
    fixes_describe(d, sizeof(d));
    snprintf(it->plan, sizeof(it->plan),
             "Downloads the newest fixes list from the DS Medic server with your Wi-Fi settings, so the tips here "
             "show the latest advice. %s\n%s",
             A.set.unlock == DM_CONSENT_IN ? "It also looks for features unlocked for this console."
                                           : "Only the app's version and build are sent.",
             d);
    it = fx_add(FX_TOOL_INSTALL, ST_NONE, -1, "Install tools");
    dm_strlcpy(it->plan,
               "Homebrew tools and replacement files from the DS Medic server: nds-bootstrap, GodMode9i and more, "
               "each checked before it goes on the card. The TWiLight Menu++ and Unlaunch pages open on your phone.",
               sizeof(it->plan));
    it = fx_add(FX_TOOL_RECHECK, ST_NONE, -1, "Run the checks again");
    dm_strlcpy(it->plan, "Runs the Quick Health Check again (nothing is changed) and updates this list.",
               sizeof(it->plan));
    it = fx_add(FX_TOOL_LOG, ST_NONE, -1, "Repair log");
    dm_strlcpy(it->plan,
               "What Repair Mode did in this session. Every repair is also written to DSMedic/repair_log.txt on the "
               "card and appears in the report.",
               sizeof(it->plan));
}

static const char *safety_note(fx_kind k);
static int detail_lines(const fx_item *it, char sl[2][64], int *ns);

static void fx_build(void)
{
    g_nfx = 0;
    g_ncov = 0;
    if (app_dsi() && A.nand_done && A.nand && A.sec[SEC_NAND].ran)
        build_nand();
    if (A.stor_done && A.stor && A.stor->rc == DM_FAT_OK && A.sec[SEC_STORAGE].ran)
        build_card();
    if (A.junk.ran && junk_count() > 0 && A.sec[SEC_STORAGE].ran)
        build_junk();
    if (A.sec[SEC_SETUP].ran)
        build_files();
    if (A.fw_read_ok && A.fwi.valid && A.sec[SEC_FIRMWARE].ran)
        build_firmware();
    if (A.rtc_done && A.sec[SEC_CLOCK].ran && A.rtc_a.ok)
        build_clock();
    bool pixels = A.pixels_reported && A.sec[SEC_DISPLAY].ran;
    if (g_pixels_fixed)
        cover(SEC_DISPLAY, "dead/stuck pixels");
    if (pixels)
    {
        cover(SEC_DISPLAY, "dead/stuck pixels");
        fx_item *it = fx_add(FX_PIXELS, ST_WARN, SEC_DISPLAY, "Display: stuck pixels");
        dm_strlcpy(it->problem,
                   "The display test found dead or stuck pixels. Stuck pixels (always lit in one colour) can "
                   "sometimes be brought back; dead pixels (always dark) cannot.",
                   sizeof(it->problem));
        dm_strlcpy(it->plan,
                   "Start the Stuck Pixel Fixer: it flashes quickly changing colours over the whole screen or a small "
                   "square you place over the pixel, for 5 to 30 minutes. Nothing on the console is changed.",
                   sizeof(it->plan));
    }
    build_tips();
    for (int i = 0; i < g_nhist && g_nfx < FX_MAX; i++)
        g_fx[g_nfx++] = g_hist[i];
    build_tools(pixels);
#ifdef DM_SIM
    // every text has to fit where fx_detail shows it (the simulator reports text that is cut off)
    for (int i = 0; i < g_nfx; i++)
    {
        char tmp[12][64], sl[2][64];
        const fx_item *it = &g_fx[i];
        int ns, nl = detail_lines(it, sl, &ns);
        ui_wrap(it->kind <= FX_DONE ? it->problem : it->plan, 38, tmp, nl);
        if (it->kind <= FX_DONE)
            ui_wrap(it->plan, 40, tmp, 9);
    }
#endif
    // stable sort by group
    for (int i = 1; i < g_nfx; i++)
    {
        fx_item t = g_fx[i];
        int j = i - 1;
        while (j >= 0 && g_fx[j].order > t.order)
        {
            g_fx[j + 1] = g_fx[j];
            j--;
        }
        g_fx[j + 1] = t;
    }
}

static void hist_add(const fx_item *it, const char *result)
{
    if (g_nhist == FX_HIST)
    {
        memmove(g_hist, g_hist + 1, sizeof(g_hist[0]) * (FX_HIST - 1));
        g_nhist--;
    }
    fx_item *h = &g_hist[g_nhist++];
    *h = *it;
    h->kind = FX_DONE;
    h->st = ST_PASS;
    h->order = 4;
    snprintf(h->title, sizeof(h->title), "Repaired: %s", it->title);
    dm_strlcpy(h->plan, result, sizeof(h->plan));
}

void repair_counts(int *fixes, int *tips)
{
    fx_build();
    int f = 0, t = 0;
    for (int i = 0; i < g_nfx; i++)
    {
        if (g_fx[i].kind < FX_REPAIR_END)
            f++;
        else if (g_fx[i].kind == FX_TIP)
            t++;
    }
    *fixes = f;
    *tips = t;
}

// ---------------------------------------------------------------------------
// screens

static int draw_wrapped(int scr, int x, int y, int cols, int max_lines, uint16_t col, const char *text)
{
    char lines[12][64];
    int n = ui_wrap(text, cols, lines, max_lines < 12 ? max_lines : 12);
    for (int i = 0; i < n; i++)
        ui_text(scr, &font_small, x, y + i * 11, col, lines[i]);
    return n;
}

// A preview: text that does not fit ends in "...".
static void draw_preview(int scr, int x, int y, int cols, int max_lines, uint16_t col, const char *text)
{
    char lines[12][64];
    int n = ui_wrap_clip(text, cols, lines, max_lines < 12 ? max_lines : 12);
    for (int i = 0; i < n; i++)
        ui_text(scr, &font_small, x, y + i * 11, col, lines[i]);
}

static void fx_glyph(const fx_item *it, const char **g, uint16_t *c)
{
    if (it->kind == FX_DONE)
    {
        *g = G_CHECK;
        *c = C_PASS;
    }
    else if (it->kind > FX_DONE)
    {
        *g = G_RIGHT;
        *c = C_ACC_L;
    }
    else if (it->st == ST_FAIL)
    {
        *g = G_CROSS;
        *c = C_FAIL;
    }
    else if (it->st == ST_WARN)
    {
        *g = G_WARN;
        *c = C_WARN;
    }
    else
    {
        *g = G_INFO;
        *c = C_INFO;
    }
}

static const char *fx_tag(const fx_item *it, uint16_t *c)
{
    if (it->kind < FX_REPAIR_END)
    {
        *c = C_ACC;
        return "FIX";
    }
    if (it->kind == FX_TIP)
    {
        *c = C_INFO;
        return "TIP";
    }
    if (it->kind == FX_DONE)
    {
        *c = C_PASS;
        return "DONE";
    }
    *c = C_DIM;
    return "";
}

static void fx_top(const fx_item *it)
{
    int nfix = 0, ntip = 0, ndone = 0;
    for (int i = 0; i < g_nfx; i++)
    {
        if (g_fx[i].kind < FX_REPAIR_END)
            nfix++;
        else if (g_fx[i].kind == FX_TIP)
            ntip++;
        else if (g_fx[i].kind == FX_DONE)
            ndone++;
    }
    top_header();
    char b[64];
    if (nfix || ntip)
        snprintf(b, sizeof(b), "%d repair%s " G_BULLET " %d tip%s", nfix, nfix == 1 ? "" : "s", ntip,
                 ntip == 1 ? "" : "s");
    else if (ndone)
        snprintf(b, sizeof(b), "Nothing left to repair");
    else
        snprintf(b, sizeof(b), "No problems found by the checks that ran");
    ui_text_center(SCR_TOP, &font_small, SCR_W / 2, 58, nfix ? C_ACC_L : C_DIM, b);
    ui_round_rect(SCR_TOP, 6, 72, SCR_W - 12, 116, C_PANEL);
    const char *g;
    uint16_t gc;
    fx_glyph(it, &g, &gc);
    ui_text(SCR_TOP, &font_small, 12, 78, gc, g);
    ui_text_fit(SCR_TOP, &font_bold, 22, 76, C_ACC_L, it->title, 36);
    const char *text = it->kind >= FX_DONE ? it->plan : it->problem; // done: what the repair did
    draw_preview(SCR_TOP, 12, 93, 38, 7, C_TEXT, text);
    const char *hint = it->kind < FX_REPAIR_END ? "A: see the repair"
                       : it->kind == FX_TIP     ? "A: what you can do"
                       : it->kind == FX_DONE    ? "A: details"
                                                : "A: open";
    ui_text_right(SCR_TOP, &font_small, SCR_W - 12, 175, C_ACC_L, hint);
}

#define RL_ROWS 10
#define RL_ROW_H 15
#define RL_Y0 21

static void fx_list_draw(int sel, int first)
{
    ui_clear(SCR_BOT, C_BG);
    char right[16];
    snprintf(right, sizeof(right), "%d/%d", sel + 1, g_nfx);
    bot_title("Repair Mode", right);
    for (int r = 0; r < RL_ROWS && first + r < g_nfx; r++)
    {
        int i = first + r;
        const fx_item *it = &g_fx[i];
        int y = RL_Y0 + r * RL_ROW_H;
        bool on = i == sel;
        if (on)
            ui_round_rect(SCR_BOT, 2, y, SCR_W - 10, RL_ROW_H - 1, C_SEL);
        const char *g;
        uint16_t gc;
        fx_glyph(it, &g, &gc);
        ui_text(SCR_BOT, &font_small, 6, y + 2, gc, g);
        const char *title = it->title;
        if (it->kind == FX_DONE && strncmp(title, "Repaired: ", 10) == 0)
            title += 10; // the tick and DONE say it
        uint16_t tc;
        const char *tag = fx_tag(it, &tc);
        ui_text_fit(SCR_BOT, &font_small, 16, y + 2, on ? C_WHITE : C_TEXT, title, 37 - (int)strlen(tag));
        if (tag[0])
            ui_text_right(SCR_BOT, &font_small, SCR_W - 10, y + 2, tc, tag);
    }
    if (g_nfx > RL_ROWS)
    {
        int track = RL_ROWS * RL_ROW_H;
        int h = DM_MAX(track * RL_ROWS / g_nfx, 8);
        int y = RL_Y0 + (track - h) * first / (g_nfx - RL_ROWS);
        ui_rect(SCR_BOT, SCR_W - 5, RL_Y0, 3, track, C_PANEL2);
        ui_rect(SCR_BOT, SCR_W - 5, y, 3, h, C_ACC_D);
    }
    bot_footer("A/tap: open  B: back  " G_UP G_DOWN ": move");
}

static int fx_pick(int *sel)
{
    int cur = DM_CLAMP(*sel, 0, g_nfx - 1);
    int first = 0;
    bool redraw = true;
    wait_release();
    for (;;)
    {
        if (cur < first)
            first = cur;
        if (cur >= first + RL_ROWS)
            first = cur - RL_ROWS + 1;
        if (redraw)
        {
            fx_list_draw(cur, first);
            fx_top(&g_fx[cur]);
            plat_snapshot("repair list");
            redraw = false;
        }
        top_refresh();
        plat_frame();
        const plat_input *in = plat_in();
        int old = cur, choose = -1;
        if (in->repeat & K_DOWN)
            cur = (cur + 1) % g_nfx;
        if (in->repeat & K_UP)
            cur = (cur + g_nfx - 1) % g_nfx;
        if (in->repeat & K_RIGHT)
            cur = DM_MIN(cur + RL_ROWS, g_nfx - 1);
        if (in->repeat & K_LEFT)
            cur = DM_MAX(cur - RL_ROWS, 0);
        if ((in->down & K_TOUCH) && in->px < SCR_W - 8 && in->py >= RL_Y0 && in->py < RL_Y0 + RL_ROWS * RL_ROW_H)
        {
            int i = first + (in->py - RL_Y0) / RL_ROW_H;
            if (i < g_nfx)
            {
                if (i == cur)
                    choose = i;
                cur = i;
            }
        }
        if (in->down & K_A)
            choose = cur;
        if (cur != old)
            redraw = true;
        if (choose >= 0)
        {
            *sel = choose;
            wait_release();
            return choose;
        }
        if (in->down & K_B)
        {
            *sel = cur;
            wait_release();
            return -1;
        }
    }
}

static bool is_nand(fx_kind k)
{
    return k == FX_NAND_FATSYNC || k == FX_NAND_PHOTO_FATSYNC || k == FX_NAND_TWIN;
}

static bool is_card(fx_kind k)
{
    return k >= FX_CARD_FATSYNC && k <= FX_CARD_LOST;
}

static const char *safety_note(fx_kind k)
{
    if (is_nand(k))
        return "Needs a NAND backup. A failed repair is undone automatically.";
    if (is_card(k))
        return "Undo data is saved first. A failed repair is undone automatically.";
    if (k == FX_FW_USERCOPY)
        return "A firmware backup is saved first. A failed write is undone.";
    if (k == FX_CLOCK)
        return "The old clock settings are put back if the new ones fail.";
    if (k == FX_CARD_JUNK)
        return "Nothing is deleted: they go to DSMedic/Junk with a list.";
    if (k == FX_CARD_FILES)
        return "Each file is checked first. Old copies are kept as .bak.";
    if (k == FX_PIXELS || k == FX_TOOL_PIXELS)
        return "Flashing colours: read the photosensitivity warning first.";
    if (k == FX_TIP)
        return "DS Medic cannot fix this by itself.";
    return "";
}

// Lines left for the text on the detail screen's top panel; the safety note (sl, *ns lines) takes its bottom.
static int detail_lines(const fx_item *it, char sl[2][64], int *ns)
{
    const char *safety = safety_note(it->kind);
    *ns = safety[0] ? ui_wrap(safety, 38, sl, 2) : 0;
    int ys = 186 - *ns * 11;
    return (ys - 4 - (it->kind <= FX_DONE ? 90 : 80)) / 11;
}

// "Search online": a web search for the problem, opened on a phone from a QR
// code (the DS has no modern web browser). Only the model and the problem's
// title go into it; nothing is sent from the DS.
static void search_online(const fx_item *it)
{
    char q[160], url[240];
    snprintf(q, sizeof(q), "%s %s", A.con.name, it->title);
    if (!dm_search_url(q, url, sizeof(url)))
    {
        msg_box("Search online", "This problem could not be turned into a search.");
        return;
    }
    char explain[300];
    snprintf(explain, sizeof(explain),
             "Point your phone's camera at the top screen to search the web for this problem:\n\n  %s\n\nThe "
             "search runs on your phone. Nothing is sent from the DS, and no serial numbers or addresses are in it.",
             q);
    if (!qr_screen("Search online", url, explain, "Search: DuckDuckGo"))
        msg_box("Search online", "The search could not be turned into a QR code.");
}

static void draw_detail(const fx_item *it, bool action, bool search)
{
    top_header();
    ui_round_rect(SCR_TOP, 6, 58, SCR_W - 12, 130, C_PANEL);
    const char *g;
    uint16_t gc;
    fx_glyph(it, &g, &gc);
    ui_text(SCR_TOP, &font_small, 12, 63, gc, g);
    ui_text_fit(SCR_TOP, &font_bold, 22, 61, C_ACC_L, it->title, 36);
    // the safety note sits at the bottom of the panel, the problem fills the rest
    char sl[2][64];
    int ns, nl = detail_lines(it, sl, &ns);
    int ys = 186 - ns * 11;
    if (it->kind <= FX_DONE)
    {
        ui_text(SCR_TOP, &font_small, 12, 78, it->kind == FX_DONE ? C_PASS : C_FAIL,
                it->kind == FX_DONE ? "Was:" : "Problem found:");
        draw_wrapped(SCR_TOP, 12, 90, 38, nl, C_TEXT, it->problem);
    }
    else
        draw_wrapped(SCR_TOP, 12, 80, 38, nl, C_TEXT, it->plan);
    if (ns)
    {
        ui_hline(SCR_TOP, 12, ys - 3, SCR_W - 24, C_LINE);
        for (int i = 0; i < ns; i++)
            ui_text(SCR_TOP, &font_small, 12, ys + i * 11, C_DIM, sl[i]);
    }

    ui_clear(SCR_BOT, C_BG);
    bot_title(it->kind == FX_TIP ? "Advice" : (it->kind == FX_DONE ? "Done" : "Repair"), "");
    const char *head = it->kind == FX_TIP    ? (it->head[0] ? it->head : "What you can do:")
                       : it->kind == FX_DONE ? "Result:"
                       : it->kind > FX_DONE  ? "About this tool:"
                                             : "What DS Medic will do:";
    ui_text(SCR_BOT, &font_bold, 8, 22, C_ACC_L, head);
    draw_wrapped(SCR_BOT, 8, 38, 40, 9, C_TEXT, it->kind > FX_DONE ? "" : it->plan);
    if (it->kind > FX_DONE)
        draw_wrapped(SCR_BOT, 8, 38, 40, 9, C_DIM, "Press A to start, B to go back.");
    const char *go = it->kind < FX_REPAIR_END && it->kind != FX_PIXELS ? "A: Repair"
                     : it->kind == FX_TOOL_ONLINE                     ? "A: Check"
                                                                      : "A: Start";
    if (action && search)
    {
        bot_button(6, 146, 78, 28, go, true);
        bot_button(89, 146, 78, 28, "Y: Search", false);
        bot_button(172, 146, 78, 28, "B: Back", false);
        bot_footer("A: go ahead  Y: search online  B: back");
    }
    else if (action)
    {
        bot_button(14, 146, 108, 28, go, true);
        bot_button(134, 146, 108, 28, "B: Back", false);
        bot_footer("A: go ahead  B: back");
    }
    else if (search)
    {
        bot_button(14, 146, 108, 28, "Y: Search online", false);
        bot_button(134, 146, 108, 28, "B: Back", true);
        bot_footer("Y: search online  A/B: back");
    }
    else
    {
        bot_button(88, 146, 80, 28, "B: Back", true);
        bot_footer("A/B: back");
    }
    plat_snapshot("repair detail");
}

// Shows what is wrong and what DS Medic would do. true = go ahead.
static bool fx_detail(const fx_item *it)
{
    bool action = it->kind < FX_REPAIR_END || it->kind == FX_TOOL_PIXELS || it->kind == FX_TOOL_BACKUP ||
                  it->kind == FX_TOOL_ONLINE || it->kind == FX_TOOL_INSTALL;
    // problems (repairs and tips) can be searched for on the web
    bool search = it->kind < FX_DONE;
    draw_detail(it, action, search);
    wait_release();
    for (;;)
    {
        top_refresh();
        plat_frame();
        const plat_input *in = plat_in();
        bool go = action && ((in->down & K_A) || (search ? hit(6, 146, 78, 28) : hit(14, 146, 108, 28)));
        if (go)
        {
            wait_release();
            return true;
        }
        if (search && ((in->down & K_Y) || (action ? hit(89, 146, 78, 28) : hit(14, 146, 108, 28))))
        {
            wait_release();
            search_online(it);
            draw_detail(it, action, search);
            continue;
        }
        bool back = (in->down & K_B) || (!action && (in->down & K_A)) || plat_quit_requested() ||
                    (action ? hit(search ? 172 : 134, 146, search ? 78 : 108, 28)
                            : (search ? hit(134, 146, 108, 28) : hit(88, 146, 80, 28)));
        if (back)
        {
            wait_release();
            return false;
        }
    }
}

// The warning before a repair. strong: "NOT responsible", needs L+R+A.
static bool warning_screen(bool strong, const char *risk)
{
    return app_warning(strong, "Before you repair", risk, "You use Repair Mode at your own risk.");
}

static void result_top(dm_status st, const char *headline)
{
    top_header();
    top_identity(58);
    uint16_t c = ui_status_color(st);
    ui_round_rect(SCR_TOP, 16, 96, SCR_W - 32, 60, C_PANEL);
    char b[64];
    snprintf(b, sizeof(b), "%s %s", ui_status_glyph(st), headline);
    ui_text_center(SCR_TOP, &font_bold, SCR_W / 2, 112, c, b);
    ui_text_center(SCR_TOP, &font_small, SCR_W / 2, 132, C_DIM, "Details on the bottom screen");
}

// Top screen while the last confirmation is on the bottom screen.
static void confirm_top(const fx_item *it)
{
    top_header();
    top_identity(58);
    ui_round_rect(SCR_TOP, 16, 96, SCR_W - 32, 60, C_PANEL);
    ui_text_center(SCR_TOP, &font_bold, SCR_W / 2, 106, C_ACC_L, it->title);
    ui_text_center(SCR_TOP, &font_small, SCR_W / 2, 126, C_TEXT, "Nothing has been changed yet.");
    ui_text_center(SCR_TOP, &font_small, SCR_W / 2, 138, C_DIM, "Confirm on the bottom screen");
}

static void show_result(dm_status st, const char *headline, const char *text)
{
    result_top(st, headline);
    msg_box(headline, text);
}

static bool power_ok(void)
{
    dm_battery b;
    dm_battery_decode(plat_battery_raw(), A.hw.dsi_mode, &b);
    if (!b.valid || b.charging || b.bars >= 2)
        return true;
    show_result(ST_WARN, "Battery too low",
                "A repair must not be cut short by a flat battery.\n\nConnect the charger (or charge the console "
                "first), then try again. Nothing was changed.");
    return false;
}

static void refused(const fx_item *it, const char *why)
{
    char t[400];
    snprintf(t, sizeof(t), "%s\n\nNothing was changed.", why && why[0] ? why : "The repair could not start.");
    repair_log(ST_INFO, "%s: not repaired (%s)", it->title, why && why[0] ? why : "could not start");
    show_result(ST_INFO, "Not repaired", t);
}

// ---------------------------------------------------------------------------
// file system repairs (NAND and card)

typedef struct
{
    const dm_blockdev *rw, *ro;
    uint32_t device;
    uint32_t part_lba, part_sectors;
    uint32_t fp;
} fx_target;

typedef struct
{
    int src;
    uint32_t nsec, src_err, freed;
    bool creates;
} fx_plan_info;

static bool g_cancelled;

static bool plan_cb(void *ctx, int pct, const char *what)
{
    (void)ctx;
    if (!work_tick(pct, what))
        g_cancelled = true;
    return !g_cancelled;
}

static bool fx_target_get(const fx_item *it, fx_target *t, char *why, size_t wl)
{
    memset(t, 0, sizeof(*t));
    const dm_fat *pv;
    if (is_nand(it->kind))
    {
        if (!A.nand)
            return false;
        t->rw = app_dsi() ? plat_bd_nand_rw() : NULL;
        t->ro = app_dsi() ? plat_bd_nand() : NULL;
        t->device = DM_DEV_NAND;
        pv = it->kind == FX_NAND_PHOTO_FATSYNC ? &A.nand->photo : &A.nand->main;
    }
    else
    {
        if (!A.stor)
            return false;
        if (app_cannot(DM_NEED_WRITE, why, wl))
            return false;
        t->rw = plat_bd_card_rw();
        t->ro = plat_bd_card();
        t->device = DM_DEV_CARD;
        pv = &A.stor->v;
    }
    t->part_lba = pv->part_lba;
    t->part_sectors = pv->part_sectors;
    if (!t->rw || !t->ro)
    {
        snprintf(why, wl, "The %s cannot be written from here.", t->device == DM_DEV_NAND ? "NAND" : "card");
        return false;
    }
    t->fp = repair_fingerprint(t->device);
    if (!t->fp)
    {
        snprintf(why, wl, "The %s could not be identified.", t->device == DM_DEV_NAND ? "NAND" : "card");
        return false;
    }
    return true;
}

static bool fx_plan(const fx_item *it, dm_fat *v, dm_changeset *cs, fx_plan_info *pi, char *why, size_t wl)
{
    switch (it->kind)
    {
    case FX_NAND_FATSYNC:
    case FX_NAND_PHOTO_FATSYNC:
    case FX_CARD_FATSYNC:
        return dm_fix_plan_fat_sync(v, cs, &pi->src, &pi->nsec, &pi->src_err, plan_cb, NULL, why, wl);
    case FX_CARD_DIRTY:
        return dm_fix_plan_dirty(v, cs, plan_cb, NULL, why, wl);
    case FX_CARD_FSINFO:
        return dm_fix_plan_fsinfo(v, cs, why, wl);
    case FX_CARD_BACKUPBOOT:
        return dm_fix_plan_backup_boot(v, cs, why, wl);
    case FX_CARD_LOST:
        return dm_fix_plan_lost(v, cs, &pi->freed, plan_cb, NULL, why, wl);
    case FX_NAND_TWIN:
        return dm_fix_plan_twin(v, cs, it->path, it->twin, &pi->creates, why, wl);
    default:
        snprintf(why, wl, "Not a file system repair.");
        return false;
    }
}

// The problem is gone, judged from the volume as it is now.
static bool fx_check(const fx_item *it, dm_fat *v, const fx_plan_info *pi, char *why, size_t wl)
{
    switch (it->kind)
    {
    case FX_NAND_FATSYNC:
    case FX_NAND_PHOTO_FATSYNC:
    case FX_CARD_FATSYNC:
        return dm_fix_check_fat_sync(v, pi->src_err, why, wl);
    case FX_CARD_DIRTY:
        return dm_fix_check_dirty(v, why, wl);
    case FX_CARD_FSINFO:
        return dm_fix_check_fsinfo(v, why, wl);
    case FX_CARD_BACKUPBOOT:
        return dm_fix_check_backup_boot(v, why, wl);
    case FX_CARD_LOST:
        return dm_fix_check_lost(v, why, wl);
    case FX_NAND_TWIN:
        return dm_fix_check_twin(v, it->path, it->twin, why, wl);
    default:
        return false;
    }
}

// Puts back the data recorded in the journal (after a failed check, or to
// retry a rollback that could not finish).
static dm_tx_result undo_now(const fx_target *t, dm_tx_report *r)
{
    bool card = t->device == DM_DEV_CARD;
    if (card)
        plat_card_prepare();
    const dm_jstore *js = repair_journal(false);
    if (js)
        repair_journal_settle();
    dm_tx_result res;
    if (js)
        res = dm_tx_undo(t->rw, js, t->fp, work_progress_cb, NULL, r);
    else
    {
        memset(r, 0, sizeof(*r));
        dm_strlcpy(r->error, "The undo journal could not be opened.", sizeof(r->error));
        res = DM_TX_ABORTED;
    }
    repair_journal_close();
    if (card)
        plat_card_sync();
    return res;
}

static void refresh_after(const fx_item *it)
{
    if (is_nand(it->kind))
        run_nand(false);
    else if (is_card(it->kind))
    {
        bool chk = A.stor && A.stor->chk_ran;
        run_storage(chk);
    }
    else if (it->kind == FX_FW_USERCOPY)
        run_firmware();
    else if (it->kind == FX_CLOCK)
        run_clock();
}

static void damaged_help(const fx_target *t, char *out, size_t len)
{
    if (t->device == DM_DEV_NAND)
        snprintf(out, len,
                 "The undo data is kept on the SD card and DS Medic tries again at every start. Keep the console "
                 "on. If it stops starting, restore your NAND backup.");
    else
        snprintf(out, len,
                 "The undo data is kept and DS Medic tries again at every start. Copy your files to a PC and check "
                 "the card there.");
}

// Offers to retry putting the original data back until it works or the user stops.
static void retry_undo(const fx_item *it, const fx_target *t)
{
    for (;;)
    {
        if (!ask_yes_no("Repair failed", "Some of the original data could not be put back yet.\n\nTry again now?",
                        "Try again", "Later"))
            return;
        dm_tx_report r;
        plat_sleep_allowed(false);
        work_begin_repair("Undoing the repair", "Putting the original data back...");
        dm_tx_result res = undo_now(t, &r);
        work_end();
        plat_sleep_allowed(true);
        if (res == DM_TX_ROLLED_BACK || res == DM_TX_NOCHANGE)
        {
            repair_log(ST_PASS, "%s: original data put back on a later try", it->title);
            show_result(ST_WARN, "Put back",
                        "Everything is back how it was before the repair (read back and checked).\n\nNothing is "
                        "worse than before.");
            return;
        }
        repair_log(ST_FAIL, "%s: putting the data back failed again (%s)", it->title, r.error);
    }
}

static void fx_run_fat(fx_item *it)
{
    char why[320] = "";
    fx_target t;
    if (!fx_target_get(it, &t, why, sizeof(why)))
    {
        refused(it, why);
        return;
    }
    bool nand = t.device == DM_DEV_NAND;

    // The undo journal first: creating it changes the card, so it must
    // happen before the repair is planned.
    const dm_jstore *js = repair_journal(true);
    dm_jinfo ji;
    if (js && dm_journal_info(js, &ji) && dm_jstate_pending(ji.state))
    {
        repair_journal_close();
        if (!repair_resume(false))
            return;
        js = repair_journal(true);
    }
    if (!js)
    {
        refused(it, "The undo journal (DSMedic/undo.jnl, about 1 MB) could not be created on the card.");
        return;
    }
    if ((!nand && !plat_card_prepare()) || !repair_journal_settle())
    {
        repair_journal_close();
        refused(it, "The card's file system driver could not be prepared for the repair.");
        return;
    }

    // Plan on a fresh read of the volume.
    dm_fat *v = calloc(1, sizeof(dm_fat));
    dm_changeset cs;
    dm_cs_init(&cs, t.rw);
    fx_plan_info pi;
    memset(&pi, 0, sizeof(pi));
    bool planned = false, already = false;
    g_cancelled = false;
    if (!v)
        dm_strlcpy(why, "Out of memory.", sizeof(why));
    else
    {
        work_begin("Repair Mode", "Planning the repair (nothing is written yet)...");
        if (dm_fat_mount(v, t.rw, t.part_lba, t.part_sectors) != DM_FAT_OK)
            dm_strlcpy(why, "The file system could not be opened.", sizeof(why));
        else
        {
            planned = fx_plan(it, v, &cs, &pi, why, sizeof(why));
            if (!planned && !g_cancelled)
            {
                fx_plan_info any = pi;
                any.src_err = 0xFFFFFFFFu;
                work_tick(-1, "Checking whether the problem is still there...");
                already = fx_check(it, v, &any, NULL, 0);
            }
        }
        work_end();
    }
    if (!planned)
    {
        dm_cs_free(&cs);
        free(v);
        repair_journal_close();
        if (g_cancelled)
            msg_box("Repair cancelled", "Nothing was changed.");
        else if (already)
        {
            repair_log(ST_PASS, "%s: already fine, nothing needed changing", it->title);
            hist_add(it, "The problem was already gone when DS Medic looked again, so nothing was changed.");
            show_result(ST_PASS, "Already fine",
                        "The problem is no longer there (it may have been fixed by the card's file system driver). "
                        "Nothing was changed.");
            refresh_after(it);
        }
        else
            refused(it, why);
        return;
    }

    // Last confirmation, with the size of the change.
    char q[480];
    snprintf(q, sizeof(q),
             "%s\n\n%lu sector(s) of the %s will be changed. Their current contents are saved on the card first. "
             "If anything goes wrong, everything is put back automatically.\n\nKeep the console on until it says "
             "it is done.",
             it->title, (unsigned long)cs.n, nand ? "NAND" : "card");
    confirm_top(it);
    if (!ask_yes_no("Start the repair?", q, "Repair now", "Cancel"))
    {
        dm_cs_free(&cs);
        free(v);
        repair_journal_close();
        msg_box("Repair cancelled", "Nothing was changed.");
        return;
    }

    dm_tx_opts o;
    memset(&o, 0, sizeof(o));
    o.js = js;
    o.device = t.device;
    o.fingerprint = t.fp;
    o.time = (uint32_t)plat_unix_time();
    o.title = it->title;
    o.min_sector = t.part_lba + 1; // never the partition's boot sector
    o.max_sector = t.part_lba + t.part_sectors;
    o.cb = work_progress_cb;
    dm_tx_report r;
    plat_sleep_allowed(false);
    work_begin_repair("Repairing", "Saving undo data...");
    dm_tx_result res = dm_tx_apply(&cs, &o, &r);
    dm_cs_free(&cs);
    repair_journal_close();
    if (!nand)
        plat_card_sync(); // the card's driver must re-read what was changed

    // Check the result on a fresh read; undo if the check fails.
    bool verified = false;
    char cwhy[200] = "";
    dm_tx_result ures = DM_TX_NOCHANGE;
    dm_tx_report ur;
    memset(&ur, 0, sizeof(ur));
    if (res == DM_TX_OK)
    {
        work_tick(-1, "Checking the repaired file system...");
        memset(v, 0, sizeof(*v));
        if (dm_fat_mount(v, t.ro, t.part_lba, t.part_sectors) != DM_FAT_OK)
            dm_strlcpy(cwhy, "the file system could not be opened after the repair", sizeof(cwhy));
        else
            verified = fx_check(it, v, &pi, cwhy, sizeof(cwhy));
        if (verified && plat_sim_fault("post-check"))
        {
            verified = false;
            dm_strlcpy(cwhy, "a test fault made the check fail", sizeof(cwhy));
        }
        if (!verified)
        {
            work_tick(-1, "The check failed: putting the original data back...");
            ures = undo_now(&t, &ur);
        }
    }
    work_end();
    plat_sleep_allowed(true);
    free(v);

    // Tell the user and keep a record.
    char text[560], help[200];
    switch (res)
    {
    case DM_TX_OK:
        if (verified)
        {
            snprintf(text, sizeof(text),
                     "%s\n\n%lu sector(s) were changed, each one read back and checked, and the file system was "
                     "checked again afterwards.\n\nA record was added to DSMedic/repair_log.txt.",
                     it->title, (unsigned long)r.written);
            repair_log(ST_PASS, "%s: repaired and verified (%lu sector(s) changed)", it->title,
                       (unsigned long)r.written);
            char res_text[200];
            snprintf(res_text, sizeof(res_text), "Repaired and verified: %lu sector(s) changed.",
                     (unsigned long)r.written);
            hist_add(it, res_text);
            show_result(ST_PASS, "Repaired", text);
            refresh_after(it);
        }
        else if (ures == DM_TX_ROLLED_BACK || ures == DM_TX_NOCHANGE)
        {
            snprintf(text, sizeof(text),
                     "The repair was written, but the check afterwards found a problem (%s).\n\nSo DS Medic put "
                     "everything back how it was: %lu sector(s), read back and checked. Nothing is worse than "
                     "before.",
                     cwhy, (unsigned long)ur.restored);
            repair_log(ST_WARN, "%s: check after the repair failed (%s); everything put back", it->title, cwhy);
            show_result(ST_WARN, "Repair undone", text);
        }
        else
        {
            damaged_help(&t, help, sizeof(help));
            snprintf(text, sizeof(text),
                     "The check after the repair failed (%s), and putting the original data back failed too (%s).\n\n%s",
                     cwhy, ur.error, help);
            repair_log(ST_FAIL, "%s: check failed (%s) and the undo failed (%s)", it->title, cwhy, ur.error);
            show_result(ST_FAIL, "Repair failed", text);
            retry_undo(it, &t);
        }
        break;
    case DM_TX_ROLLED_BACK:
        snprintf(text, sizeof(text),
                 "Writing failed: %s\n\nDS Medic put every changed sector back how it was and read them back to "
                 "check (%lu sector(s)). Nothing is worse than before.%s",
                 r.error, (unsigned long)r.restored,
                 nand ? "\n\nThe NAND may be failing: keep your NAND backup safe." : "");
        repair_log(ST_WARN, "%s: write failed (%s); everything put back", it->title, r.error);
        show_result(ST_WARN, "Failed - put back", text);
        break;
    case DM_TX_NOCHANGE:
        repair_log(ST_PASS, "%s: the device already held the repaired data", it->title);
        hist_add(it, "Nothing needed changing.");
        show_result(ST_PASS, "Nothing to change",
                    "The device already holds the repaired data. Nothing was changed.");
        refresh_after(it);
        break;
    case DM_TX_DAMAGED:
        damaged_help(&t, help, sizeof(help));
        snprintf(text, sizeof(text), "Writing failed (%s) and %lu sector(s) could not be put back.\n\n%s", r.error,
                 (unsigned long)(r.written + 1 > r.restored ? r.written + 1 - r.restored : 0), help);
        repair_log(ST_FAIL, "%s: write failed (%s) and the rollback was incomplete", it->title, r.error);
        show_result(ST_FAIL, "Repair failed", text);
        retry_undo(it, &t);
        break;
    case DM_TX_ABORTED:
    default:
        refused(it, r.error);
        break;
    }
}

// ---------------------------------------------------------------------------
// NAND: warning and backup

static const char k_nand_risk[] =
    "Repairing the NAND writes to your DSi's internal storage. If something goes wrong (a power cut, a failing NAND "
    "chip, or a problem DS Medic did not foresee) the console may not start until a NAND backup is restored.\n\nDS "
    "Medic saves undo data first and puts everything back if a repair fails, but it cannot rule this out.";

static bool nand_preflight(void)
{
    if (!app_dsi() || !plat_bd_nand_rw())
    {
        show_result(ST_INFO, "DSi mode needed", "NAND repairs need DS Medic running in DSi mode. Nothing was changed.");
        return false;
    }
    if (!power_ok())
        return false;
    if (!warning_screen(true, k_nand_risk))
        return false;
    char path[DM_PATH_MAX];
    if (nand_backup_find(path, sizeof(path)))
    {
        char t[DM_PATH_MAX + 120];
        snprintf(t, sizeof(t), "A NAND backup of this console was found:\n%s\n\nKeep a copy of it on a PC.", path);
        msg_box("NAND backup found", t);
        return true;
    }
    if (!ask_yes_no("NAND backup needed",
                    "No NAND backup of this console was found on the card (DS Medic looks in the root folder and in "
                    "DSMedic).\n\nA backup is required before any NAND repair. Make one now? It needs about 241 MB "
                    "free and takes a few minutes.",
                    "Make backup", "Cancel"))
        return false;
    return nand_backup_make(path, sizeof(path));
}

static void tool_backup(void)
{
    char path[DM_PATH_MAX];
    if (nand_backup_find(path, sizeof(path)))
    {
        char t[DM_PATH_MAX + 160];
        snprintf(t, sizeof(t), "A NAND backup of this console is already on the card:\n%s\n\nMake another one?",
                 path);
        if (!ask_yes_no("NAND backup", t, "Make another", "Back"))
            return;
    }
    nand_backup_make(path, sizeof(path));
}

// ---------------------------------------------------------------------------
// firmware settings copy

static const char k_fw_risk[] =
    "Repairing the settings writes to the firmware flash chip. If the power fails at the wrong moment, the settings "
    "can be lost and, rarely, the console may not start.\n\nDS Medic rewrites only the damaged settings copy, never "
    "the firmware code. It makes a backup first and undoes a failed write.";

static void fx_run_fw(fx_item *it)
{
    uint32_t size = A.fw_size;
    uint8_t *img = malloc(size);
    char t[480];
    if (!img || !plat_firmware_read(0, img, size))
    {
        free(img);
        refused(it, "The firmware could not be read.");
        return;
    }
    dm_fw_info fi;
    if (!dm_fw_parse(img, size, &fi) || !fi.valid || fi.user_off < 0x200 || fi.user_off + 0x200 > size)
    {
        free(img);
        refused(it, "The firmware layout is not one DS Medic can repair.");
        return;
    }
    if (fi.copy[0].crc_ok && fi.copy[1].crc_ok)
    {
        free(img);
        repair_log(ST_PASS, "%s: already fine, nothing needed changing", it->title);
        show_result(ST_PASS, "Already fine", "Both settings copies are intact now. Nothing was changed.");
        refresh_after(it);
        return;
    }
    if (!fi.copy[0].crc_ok && !fi.copy[1].crc_ok)
    {
        free(img);
        refused(it, "Both settings copies are damaged now, so there is no good copy to repair from. Set everything "
                    "again in System Settings.");
        return;
    }
    int good = fi.copy[0].crc_ok ? 0 : 1, bad = 1 - good;
    char bpath[DM_PATH_MAX];
    if (!firmware_backup_save(img, size, bpath, sizeof(bpath)))
    {
        free(img);
        refused(it, "The firmware backup could not be saved on the card.");
        return;
    }
    uint32_t bad_off = fi.user_off + (uint32_t)bad * 0x100;
    uint8_t page[256], orig[256];
    memcpy(orig, img + bad_off, 256);
    memcpy(page, img + fi.user_off + (uint32_t)good * 0x100, 256);
    // Older update counter than the good copy, so the good copy stays in use.
    dm_wr16le(page + 0x70, (uint16_t)((fi.copy[good].counter - 1) & 0x7F));
    snprintf(t, sizeof(t),
             "Settings copy %c will be replaced with a copy of the good settings (copy %c).\n\nFirmware backup "
             "saved:\n%s\n\nKeep the console on until it says it is done.",
             bad ? 'B' : 'A', good ? 'B' : 'A', bpath);
    confirm_top(it);
    if (!ask_yes_no("Start the repair?", t, "Repair now", "Cancel"))
    {
        free(img);
        msg_box("Repair cancelled", "Nothing was changed.");
        return;
    }
    plat_sleep_allowed(false);
    work_begin_repair("Repairing", "Writing the settings copy...");
    bool ok = plat_firmware_write(bad_off, page, 256);
    char err[120] = "";
    if (!ok)
        dm_strlcpy(err, "the flash chip reported an error", sizeof(err));
    uint8_t chk[512];
    if (ok)
    {
        work_tick(-1, "Checking the settings copies...");
        ok = plat_firmware_read(fi.user_off, chk, 512) && memcmp(chk + bad * 0x100, page, 256) == 0 &&
             memcmp(chk + good * 0x100, img + fi.user_off + good * 0x100, 256) == 0;
        if (ok)
        {
            memcpy(img + fi.user_off, chk, 512);
            dm_fw_info f2;
            ok = dm_fw_parse(img, size, &f2) && f2.copy[0].crc_ok && f2.copy[1].crc_ok && f2.active == good;
        }
        if (!ok)
            dm_strlcpy(err, "the settings did not read back correctly", sizeof(err));
    }
    bool restored = false;
    if (!ok)
    {
        // The read-back decides: a write can report an error after it
        // reached the chip, or seem fine when it did not.
        work_tick(-1, "Putting the old data back...");
        uint8_t back[256];
        for (int a = 0; a < 3 && !restored; a++)
        {
            plat_firmware_write(bad_off, orig, 256);
            restored = plat_firmware_read(bad_off, back, 256) && memcmp(back, orig, 256) == 0;
        }
    }
    work_end();
    plat_sleep_allowed(true);
    if (ok)
    {
        if (A.fw && A.fw_size == size)
        {
            memcpy(A.fw + fi.user_off, chk, 512);
            dm_fw_parse(A.fw, A.fw_size, &A.fwi);
        }
        repair_log(ST_PASS, "%s: settings copy %c rebuilt from copy %c and verified", it->title, bad ? 'B' : 'A',
                   good ? 'B' : 'A');
        hist_add(it, "Repaired and verified: both settings copies are intact.");
        snprintf(t, sizeof(t),
                 "Both settings copies are intact again (read back and checked).\n\nThe firmware backup stays on "
                 "the card:\n%s",
                 bpath);
        show_result(ST_PASS, "Repaired", t);
        refresh_after(it);
    }
    else if (restored)
    {
        repair_log(ST_WARN, "%s: write failed (%s); old data put back", it->title, err);
        snprintf(t, sizeof(t),
                 "The repair did not work (%s), so DS Medic put the old data back (checked). Nothing is worse than "
                 "before: the good settings copy was never touched.",
                 err);
        show_result(ST_WARN, "Failed - put back", t);
    }
    else
    {
        repair_log(ST_FAIL, "%s: write failed (%s) and the old data could not be put back", it->title, err);
        snprintf(t, sizeof(t),
                 "The repair did not work (%s) and the old data of the damaged copy could not be put back. The good "
                 "copy was never touched, so the console keeps its settings.\n\nBackup: %s",
                 err, bpath);
        show_result(ST_FAIL, "Repair failed", t);
    }
    free(img);
}

// ---------------------------------------------------------------------------
// clock

static bool rtc_read(dm_rtc_sample *o)
{
    dm_arm7_info a7;
    memset(o, 0, sizeof(*o));
    if (!plat_arm7(DM_CMD_RTC, 0, &a7))
        return false;
    o->ok = a7.rtc_ok;
    o->stat1 = a7.rtc_stat1;
    o->stat2 = a7.rtc_stat2;
    memcpy(o->dt, a7.rtc_dt, 7);
    o->t_us = dm_time_us();
    return o->ok;
}

static uint8_t bcd(int v)
{
    return (uint8_t)(((v / 10) << 4) | (v % 10));
}

// Puts the clock back as it was in *cur (moved on by the time since).
static bool rtc_restore(const dm_rtc_sample *cur)
{
    uint8_t old[9];
    old[0] = (uint8_t)(cur->stat1 & 0x0E);
    old[1] = cur->stat2;
    dm_datetime cd;
    bool valid = dm_rtc_to_datetime(cur, &cd);
    int64_t want = 0;
    memcpy(old + 2, cur->dt, 7);
    if (valid)
    {
        want = cd.unix_time + (int64_t)((dm_time_us() - cur->t_us) / 1000000);
        int y, mo, d, hh, mi, ss;
        dm_civil_from_unix(want, &y, &mo, &d, &hh, &mi, &ss);
        if (dm_rtc_encode(y, mo, d, hh, mi, ss, old + 2) && !(cur->stat1 & 0x02))
            old[6] = (uint8_t)(bcd(hh % 12) | (hh >= 12 ? 0x40 : 0)); // 12-hour mode
        else if (y < 2000 || y > 2099)
            memcpy(old + 2, cur->dt, 7);
    }
    dm_arm7_info out;
    if (!plat_rtc_write(old, false, &out) || !out.rtc_ok)
        return false;
    if ((out.rtc_stat1 & 0x0E) != old[0] || out.rtc_stat2 != old[1])
        return false;
    if (!valid)
        return memcmp(out.rtc_dt, old + 2, 7) == 0;
    dm_rtc_sample s;
    memset(&s, 0, sizeof(s));
    s.ok = true;
    s.stat1 = out.rtc_stat1;
    s.stat2 = out.rtc_stat2;
    memcpy(s.dt, out.rtc_dt, 7);
    dm_datetime sd;
    return dm_rtc_to_datetime(&s, &sd) && sd.unix_time >= want - 1 && sd.unix_time <= want + 2;
}

static void build_date(int *y, int *m, int *d)
{
    static const char mon[] = "JanFebMarAprMayJunJulAugSepOctNovDec";
    const char *s = __DATE__;
    *m = 1;
    for (int i = 0; i < 12; i++)
        if (strncmp(s, mon + i * 3, 3) == 0)
            *m = i + 1;
    *d = atoi(s + 4);
    *y = atoi(s + 7);
}

// Date/time editor. Returns false when cancelled.
static bool clock_editor(int v[5], const char *note)
{
    static const int lo[5] = { 2000, 1, 1, 0, 0 }, hi[5] = { 2099, 12, 31, 23, 59 };
    static const int fx[5] = { 22, 84, 134, 184, 220 }, fw[5] = { 52, 32, 32, 32, 32 };
    static const char *const names[5] = { "Year", "Month", "Day", "Hour", "Minute" };
    int f = 0;
    bool redraw = true;
    wait_release();
    for (;;)
    {
        int dmax = dm_days_in_month(v[0], v[1]);
        if (v[2] > dmax)
            v[2] = dmax;
        if (redraw)
        {
            top_header();
            ui_round_rect(SCR_TOP, 6, 58, SCR_W - 12, 130, C_PANEL);
            ui_text(SCR_TOP, &font_bold, 12, 61, C_ACC_L, "Set the clock");
            dm_rtc_sample now;
            char b[64];
            dm_datetime dn;
            if (rtc_read(&now) && dm_rtc_to_datetime(&now, &dn))
                snprintf(b, sizeof(b), "The clock shows: %04d-%02d-%02d %02d:%02d", dn.year, dn.mon, dn.day, dn.hour,
                         dn.min);
            else
                snprintf(b, sizeof(b), "The clock shows: an invalid date");
            ui_text(SCR_TOP, &font_small, 12, 80, C_DIM, b);
            draw_wrapped(SCR_TOP, 12, 98, 38, 4, C_TEXT, note);
            draw_wrapped(SCR_TOP, 12, 150, 38, 3, C_DIM,
                         "Use local time. Seconds start from 0 when you press A.");

            ui_clear(SCR_BOT, C_BG);
            bot_title("Set the clock", names[f]);
            ui_text_center(SCR_BOT, &font_small, SCR_W / 2, 26, C_DIM, "Year      Month  Day     Hour   Min");
            for (int i = 0; i < 5; i++)
            {
                bool on = i == f;
                ui_round_rect(SCR_BOT, fx[i], 58, fw[i], 26, on ? C_ACC : C_PANEL2);
                char n[8];
                snprintf(n, sizeof(n), i == 0 ? "%04d" : "%02d", v[i]);
                ui_text_center(SCR_BOT, &font_bold, fx[i] + fw[i] / 2, 64, on ? C_BLACK : C_TEXT, n);
                if (on)
                {
                    bot_button(fx[i], 38, fw[i], 18, "+", false);
                    bot_button(fx[i], 86, fw[i], 18, "-", false);
                }
            }
            ui_text(SCR_BOT, &font_bold, 76, 64, C_DIM, "-");
            ui_text(SCR_BOT, &font_bold, 124, 64, C_DIM, "-");
            ui_text(SCR_BOT, &font_bold, 214, 64, C_DIM, ":");
            bot_button(14, 146, 108, 28, "A: OK", true);
            bot_button(134, 146, 108, 28, "B: Cancel", false);
            bot_footer(G_UP G_DOWN ": change  " G_LEFT G_RIGHT ": move  A: OK  B: cancel");
            plat_snapshot("clock editor");
            redraw = false;
        }
        top_refresh();
        plat_frame();
        const plat_input *in = plat_in();
        int delta = 0;
        if (in->repeat & K_UP)
            delta = 1;
        if (in->repeat & K_DOWN)
            delta = -1;
        if (in->repeat & K_RIGHT)
        {
            f = (f + 1) % 5;
            redraw = true;
        }
        if (in->repeat & K_LEFT)
        {
            f = (f + 4) % 5;
            redraw = true;
        }
        if (in->down & K_TOUCH)
        {
            for (int i = 0; i < 5; i++)
                if (in->px >= fx[i] && in->px < fx[i] + fw[i])
                {
                    if (in->py >= 58 && in->py < 84 && f != i)
                    {
                        f = i;
                        redraw = true;
                    }
                    else if (i == f && in->py >= 38 && in->py < 56)
                        delta = 1;
                    else if (i == f && in->py >= 86 && in->py < 104)
                        delta = -1;
                }
        }
        if (delta)
        {
            int top = f == 2 ? dm_days_in_month(v[0], v[1]) : hi[f];
            v[f] += delta;
            if (v[f] > top)
                v[f] = lo[f];
            if (v[f] < lo[f])
                v[f] = top;
            redraw = true;
        }
        if ((in->down & K_A) || hit(14, 146, 108, 28))
        {
            wait_release();
            return true;
        }
        if ((in->down & K_B) || hit(134, 146, 108, 28))
        {
            wait_release();
            return false;
        }
    }
}

static void fx_run_clock(fx_item *it)
{
    dm_rtc_sample cur;
    if (!rtc_read(&cur))
    {
        refused(it, "The clock chip does not answer.");
        return;
    }
    int v[5], by, bm, bd, ss = 0;
    build_date(&by, &bm, &bd);
    const char *note;
    dm_datetime dt;
    if (dm_rtc_to_datetime(&cur, &dt) && dt.year >= by - 1)
    {
        v[0] = dt.year, v[1] = dt.mon, v[2] = dt.day, v[3] = dt.hour, v[4] = dt.min;
        note = "Starts from the time the clock shows now.";
    }
    else if (A.net_unix > 0)
    {
        int64_t t = A.net_unix + (int64_t)((dm_time_us() - A.net_unix_at_us) / 1000000);
        dm_civil_from_unix(t, &v[0], &v[1], &v[2], &v[3], &v[4], &ss);
        note = "Starts from internet time, which is UTC: add or take away the hours of your time zone.";
    }
    else
    {
        v[0] = by, v[1] = bm, v[2] = bd, v[3] = 12, v[4] = 0;
        note = "Starts from the date DS Medic was built: change it to today's date and time.";
    }
    v[0] = DM_CLAMP(v[0], 2000, 2099);
    if (!clock_editor(v, note))
    {
        msg_box("Clock not changed", "Nothing was changed.");
        return;
    }
    char t[420];
    snprintf(t, sizeof(t),
             "Set the clock to %04d-%02d-%02d %02d:%02d?\n\nThe current clock settings are kept and put back if the "
             "clock does not read back correctly afterwards.",
             v[0], v[1], v[2], v[3], v[4]);
    if (!ask_yes_no("Set the clock", t, "Set clock", "Cancel"))
    {
        msg_box("Clock not changed", "Nothing was changed.");
        return;
    }
    rtc_read(&cur); // as fresh as possible, for putting it back
    uint8_t data[9];
    data[0] = (uint8_t)(0x02 | (cur.stat1 & 0x0C)); // 24-hour mode, keep the general purpose bits
    data[1] = (uint8_t)(cur.stat2 & 0x7F);           // test mode off
    dm_rtc_encode(v[0], v[1], v[2], v[3], v[4], 0, data + 2);
    bool reset = (cur.stat1 & 0xC0) != 0; // power-loss flags: the chip needs a reset
    int64_t want = dm_unix_from_civil(v[0], v[1], v[2], v[3], v[4], 0);

    char err[120] = "";
    dm_arm7_info out;
    plat_sleep_allowed(false);
    work_begin_repair("Setting the clock", "Writing the new date and time...");
    bool ok = plat_rtc_write(data, reset, &out) && out.rtc_ok;
    if (!ok)
        dm_strlcpy(err, "The clock chip did not answer.", sizeof(err));
    dm_rtc_sample a, b;
    memset(&a, 0, sizeof(a));
    dm_datetime da, db;
    if (ok)
    {
        a.ok = true;
        a.stat1 = out.rtc_stat1;
        a.stat2 = out.rtc_stat2;
        memcpy(a.dt, out.rtc_dt, 7);
        a.t_us = dm_time_us();
        if (!dm_rtc_to_datetime(&a, &da))
            dm_strlcpy(err, "The clock reads back an invalid date.", sizeof(err));
        else if (da.unix_time < want || da.unix_time > want + 2)
            dm_strlcpy(err, "The clock reads back a different date or time.", sizeof(err));
        else if (!(a.stat1 & 0x02) || (a.stat2 & 0x80))
            dm_strlcpy(err, "The clock's settings did not read back correctly.", sizeof(err));
        ok = !err[0];
    }
    if (ok)
    {
        // It has to keep counting.
        uint64_t t0 = dm_time_us();
        while (dm_time_us() - t0 < 1600000)
            work_tick((int)((dm_time_us() - t0) * 100 / 1600000), "Checking that the clock keeps counting...");
        if (!rtc_read(&b) || !dm_rtc_to_datetime(&b, &db) || db.unix_time - da.unix_time < 1 ||
            db.unix_time - da.unix_time > 3)
        {
            dm_strlcpy(err, "The clock does not keep counting after it was set.", sizeof(err));
            ok = false;
        }
    }
    bool restored = false;
    if (!ok)
    {
        work_tick(-1, "Putting the old clock settings back...");
        restored = rtc_restore(&cur);
    }
    work_end();
    plat_sleep_allowed(true);
    if (ok)
    {
        repair_log(ST_PASS, "%s: clock set to %04d-%02d-%02d %02d:%02d and checked", it->title, v[0], v[1], v[2],
                   v[3], v[4]);
        hist_add(it, "The clock was set, read back and checked that it keeps counting.");
        snprintf(t, sizeof(t),
                 "The clock now shows %04d-%02d-%02d %02d:%02d and keeps counting (checked).%s", v[0], v[1], v[2],
                 v[3], v[4],
                 (a.stat1 & 0x40) ? "\n\nThe low-voltage flag came back: the battery may be weak." : "");
        show_result(ST_PASS, "Clock set", t);
        refresh_after(it);
    }
    else if (restored)
    {
        repair_log(ST_WARN, "%s: setting the clock failed (%s); old settings put back", it->title, err);
        snprintf(t, sizeof(t),
                 "%s\n\nDS Medic put the old clock settings back (checked). A clock that does not keep a new time "
                 "usually has a hardware fault.",
                 err);
        show_result(ST_WARN, "Failed - put back", t);
    }
    else
    {
        repair_log(ST_FAIL, "%s: setting the clock failed (%s) and the old settings could not be put back",
                   it->title, err);
        snprintf(t, sizeof(t),
                 "%s\n\nThe old settings could not be put back either. Set the date and time in System Settings.",
                 err);
        show_result(ST_FAIL, "Clock not set", t);
    }
}

// ---------------------------------------------------------------------------
// entry points

static const char k_card_risk[] =
    "Repairing the card changes its file system directly. DS Medic saves undo data first, checks every write and "
    "puts everything back if a repair fails.\n\nStill, if the card holds anything important, copy it to a PC "
    "first.";

static void fx_run_junk(fx_item *it)
{
    char why[320];
    if (app_cannot(DM_NEED_WRITE, why, sizeof(why)))
    {
        refused(it, why);
        return;
    }
    int n = junk_count();
    if (n <= 0)
    {
        refused(it, "The list of files is gone: run the storage check again first.");
        return;
    }
    char t[200];
    snprintf(t, sizeof(t), "Move %d macOS junk file(s) and folder(s) to DSMedic/Junk on the card?", n);
    if (!ask_yes_no("Move junk files", t, "Move them", "Cancel"))
        return;
    work_begin("Moving junk files", "Moving the files to DSMedic/Junk...");
    int failed = 0;
    char where[DM_PATH_MAX];
    int moved = junk_move(&failed, where, sizeof(where));
    work_end();
    if (moved < 0)
    {
        repair_log(ST_FAIL, "%s: the DSMedic/Junk folder could not be made", it->title);
        show_result(ST_FAIL, "Not repaired", "The folder DSMedic/Junk could not be made on the card. Nothing was moved.");
        return;
    }
    repair_log(failed ? ST_WARN : ST_PASS, "%s: %d moved to DSMedic/Junk, %d could not be moved", it->title, moved,
               failed);
    char res[DM_FIX_TEXT];
    if (failed)
        snprintf(res, sizeof(res),
                 "%d item(s) moved to DSMedic/Junk; %d could not be moved (read-only or in use). list.txt there says "
                 "where each one was.",
                 moved, failed);
    else
        snprintf(res, sizeof(res), "%d item(s) moved to DSMedic/Junk. list.txt there says where each one was.", moved);
    if (moved > 0)
        hist_add(it, res);
    run_storage(A.stor && A.stor->chk_ran); // look again
    show_result(failed ? ST_WARN : ST_PASS, failed ? "Partly repaired" : "Repaired", res);
}

static void fx_run_files(fx_item *it)
{
    char why[320];
    if (app_cannot(DM_NEED_WRITE, why, sizeof(why)))
    {
        refused(it, why);
        return;
    }
    char q[200];
    snprintf(q, sizeof(q),
             "Connect with your Wi-Fi settings and get new copies of the files for %d problem%s from the DS Medic "
             "server?",
             g_nfile, g_nfile == 1 ? "" : "s");
    if (!ask_yes_no("Get new files", q, "Get them", "Cancel"))
        return;
    const char *lines[FILE_LINES];
    for (int i = 0; i < g_nfile; i++)
        lines[i] = g_file_lines[i];
    int failed = 0;
    char res[DM_FIX_TEXT];
    int done = tools_fix_files(lines, g_nfile, &failed, res, sizeof(res));
    if (done < 0)
    {
        repair_log(ST_WARN, "%s: no new files (%.120s)", it->title, res);
        show_result(ST_INFO, "Not repaired", res);
        return;
    }
    repair_log(failed ? ST_WARN : ST_PASS, "%s: %d file(s) now right, %d not", it->title, done, failed);
    if (done > 0)
        hist_add(it, res);
    run_setup(); // look again
    show_result(failed ? ST_WARN : ST_PASS, failed ? (done ? "Partly repaired" : "Not repaired") : "Repaired", res);
}

static void fx_open(fx_item *it)
{
    if (it->kind == FX_TOOL_RECHECK)
    {
        int ids[SEC_COUNT];
        quick_check_run(ids);
        return;
    }
    if (it->kind == FX_TOOL_LOG)
    {
        if (A.repairs.nlines)
            view_section(&A.repairs, NULL);
        else
            msg_box("Repair log",
                    "Nothing has been repaired in this session yet. Earlier repairs are listed in "
                    "DSMedic/repair_log.txt on the card.");
        return;
    }
    if (!fx_detail(it))
        return;
    switch (it->kind)
    {
    case FX_PIXELS:
    case FX_TOOL_PIXELS:
        if (pixel_fixer())
        {
            if (it->kind == FX_PIXELS)
                hist_add(it, "The Stuck Pixel Fixer ran and the stuck pixel recovered.");
            A.pixels_reported = false;
            g_pixels_fixed = true;
        }
        break;
    case FX_TOOL_BACKUP:
        tool_backup();
        break;
    case FX_TOOL_ONLINE:
        fixes_online();
        break;
    case FX_TOOL_INSTALL:
        tools_menu();
        break;
    case FX_NAND_FATSYNC:
    case FX_NAND_PHOTO_FATSYNC:
    case FX_NAND_TWIN:
        if (nand_preflight() && bootguard_begin())
        {
            fx_run_fat(it);
            bootguard_end();
        }
        break;
    case FX_CARD_FATSYNC:
    case FX_CARD_DIRTY:
    case FX_CARD_FSINFO:
    case FX_CARD_BACKUPBOOT:
    case FX_CARD_LOST:
        if (power_ok() && warning_screen(false, k_card_risk))
            fx_run_fat(it);
        break;
    case FX_FW_USERCOPY:
        if (power_ok() && warning_screen(true, k_fw_risk))
            fx_run_fw(it);
        break;
    case FX_CLOCK:
        fx_run_clock(it);
        break;
    case FX_CARD_JUNK:
        fx_run_junk(it);
        break;
    case FX_CARD_FILES:
        fx_run_files(it);
        break;
    default:
        break;
    }
}

void repair_mode(void)
{
    if (!repair_resume(false))
    {
        msg_box("Repair Mode",
                "Repair Mode can be used again once the interrupted repair has been undone. Nothing was changed.");
        return;
    }
    bool any = false;
    for (int i = 0; i < SEC_COUNT; i++)
        any |= A.sec[i].ran;
    if (!any)
    {
        if (!ask_yes_no("Repair Mode",
                        "Repair Mode works from the results of the checks, and none have run yet.\n\nRun the Quick "
                        "Health Check now? It takes about a minute and changes nothing.",
                        "Run checks", "Back"))
            return;
        int ids[SEC_COUNT];
        quick_check_run(ids);
    }
    static bool intro_shown;
    if (!intro_shown)
    {
        intro_shown = true;
        msg_box("Repair Mode",
                "Each problem the checks found is listed with what DS Medic can do about it: FIX (a repair) or TIP "
                "(advice).\n\nNothing is changed until you open a repair, read what it does and confirm it. A repair "
                "that fails is undone automatically.");
    }
    int sel = 0;
    for (;;)
    {
        fx_build();
        int c = fx_pick(&sel);
        if (c < 0)
            return;
        fx_item it = g_fx[c]; // the list is rebuilt while the repair runs
        fx_open(&it);
    }
}

void repair_offer(void)
{
    int fixes, tips;
    repair_counts(&fixes, &tips);
    if (!fixes)
        return;
    char t[300];
    top_header();
    top_identity(58);
    ui_round_rect(SCR_TOP, 16, 96, SCR_W - 32, 60, C_PANEL);
    ui_text_center(SCR_TOP, &font_bold, SCR_W / 2, 106, C_ACC_L, A.quick_stopped ? "Checks stopped" : "Checks finished");
    snprintf(t, sizeof(t), "%d problem%s Repair Mode can fix", fixes, fixes == 1 ? "" : "s");
    ui_text_center(SCR_TOP, &font_small, SCR_W / 2, 126, C_TEXT, t);
    ui_text_center(SCR_TOP, &font_small, SCR_W / 2, 138, C_DIM, "Nothing has been changed");
    snprintf(t, sizeof(t),
             "The checks found %d problem%s that Repair Mode can try to fix%s.\n\nNothing is changed until you "
             "choose a repair and confirm it.",
             fixes, fixes == 1 ? "" : "s", tips ? ", and advice for the others" : "");
    if (ask_yes_no("Problems found", t, "Repair Mode", "See results"))
        repair_mode();
}
