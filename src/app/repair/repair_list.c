// DS Medic - Repair Mode: the list of problems.
//
// Looks through the results of the checks. What DS Medic can repair gets a
// repair, and every other warning or failure gets advice from the fixes list
// (online/help_list.c). fix_list_make() has the order in which that happens.
// SPDX-License-Identifier: MIT
#include "repairmode.h"
#include "fatfix.h"
#include "lang.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define FIX_MAX 48
#define DONE_MAX 12

static fix_item g_list[FIX_MAX];
static int g_n;
static fix_item g_done[DONE_MAX]; // repairs made in this session
static int g_ndone;
static bool g_pixels_fixed;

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

static fix_item *fix_add(fix_kind k, dm_status st, int sec, const char *title)
{
    static fix_item spare; // the list is full: this one is not shown
    fix_item *it = g_n < FIX_MAX ? &g_list[g_n++] : &spare;
    memset(it, 0, sizeof(*it));
    it->kind = k;
    it->st = st;
    it->sec = sec;
    dm_strlcpy(it->title, title, sizeof(it->title));
    if (k < FIX_REPAIR_END)
        it->order = st == ST_FAIL ? 0 : 1;
    else if (k == FIX_TIP)
        it->order = st == ST_FAIL ? 2 : 3;
    else if (k == FIX_DONE)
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

// What the user can do when a repair of the NAND is turned off (off), or not possible at all.
static void nand_advice(fix_item *it, const char *off)
{
    if (A.con.is_3ds || A.nand->is_3ds)
        dm_strlcpy(it->plan,
                   "On a 3DS, repair the DSi part of the NAND from the 3DS side (for example with GodMode9) instead.",
                   sizeof(it->plan));
    else if (!A.nand->mbr_layout_ok)
        dm_strlcpy(it->plan,
                   "The NAND's partition layout is unusual, so DS Medic does not write to it. Ask for help with your DS "
                   "Medic report.",
                   sizeof(it->plan));
    else
        phrase(it->plan, sizeof(it->plan),
               "%s\n\nDS Medic has an experimental repair for it, which is turned off: Settings > Experimental NAND tools.",
               off);
}

// The two files with the DSi's settings. The DSi goes on with one of them and
// repairs the other one itself, so that way goes first. Without both it
// starts its first-time setup.
static void build_settings(const dm_nand *n, bool rw, const dm_sysfile *const f[2])
{
    bool good[2] = { f[0]->state == DM_FILE_GOOD, f[1]->state == DM_FILE_GOOD };
    if (!good[0] && !good[1])
    {
        fix_item *it = fix_add(FIX_TIP, ST_WARN, SEC_NAND, "NAND: both settings files damaged");
        dm_strlcpy(it->problem,
                   "The DSi keeps its settings in two files, TWLCFG0.dat and TWLCFG1.dat, and both are missing or damaged.",
                   sizeof(it->problem));
        dm_strlcpy(it->plan,
                   "Turn the DSi off and on: its own menu starts the first-time setup (language, date, user name...) and "
                   "writes new files. Games and photos stay. A NAND backup made before the problem would bring the old "
                   "settings back.",
                   sizeof(it->plan));
        return;
    }
    if (good[0] && good[1])
        return;
    const dm_sysfile *bad = f[good[0]], *twin = f[!good[0]];
    static const char *const k_short[] = { "", "missing", "blank", "damaged" };
    static const char *const k_long[] = { "", "missing", "blank (erased)", "damaged (wrong checksum)" };
    char title[48];
    phrase(title, sizeof(title), "NAND: %s %s", short_name(bad->path), k_short[bad->state]);
    // a file that still has something in it is never written over
    bool fix = rw && bad->state != DM_FILE_DAMAGED;
    fix_item *it = fix_add(fix ? FIX_NAND_TWIN : FIX_TIP, ST_WARN, SEC_NAND, title);
    phrase(it->problem, sizeof(it->problem),
           "%s is %s. The DSi has its settings twice and uses the good file %s, so nothing is lost.", bad->path,
           k_long[bad->state], short_name(twin->path));
    if (fix)
    {
        it->path = bad->path;
        it->twin = twin->path;
        phrase(it->plan, sizeof(it->plan),
               bad->state == DM_FILE_BLANK
                   ? "Copy the good file %s into this one, in the same place. Nothing else on the NAND is changed. The DSi "
                     "also does this itself when you open System Settings in its own menu."
                   : "Make the file again in /shared1, as a copy of %s. Nothing else on the NAND is changed. The DSi also "
                     "does this itself when you open System Settings in its own menu.",
               short_name(twin->path));
    }
    else
    {
        static const char k_itself[] = "Open System Settings in the DSi's own menu once: the DSi then writes both files "
                                       "anew. Run the checks again after that.";
        if (bad->state == DM_FILE_DAMAGED)
            dm_strlcpy(it->plan, k_itself, sizeof(it->plan));
        else
            nand_advice(it, k_itself);
    }
}

// The system's own files.
static void build_nand_files(const dm_nand *n, bool rw)
{
    const dm_sysfile *settings[2];
    int ns = 0;
    for (int i = 0; i < n->nsys; i++)
    {
        const dm_sysfile *f = &n->sys[i];
        if (f->need == DM_NEED_SETTINGS && ns < 2)
            settings[ns++] = f;
        if (f->need == DM_NEED_NONE || f->state == DM_FILE_GOOD)
            continue;
        static const char *const k_line[] = { "", "Missing: ", "Blank/erased: ", "Damaged: " };
        static const char *const k_state[] = { "", "missing", "blank", "damaged" };
        char text[64];
        snprintf(text, sizeof(text), "%s%s", k_line[f->state], f->path);
        cover(SEC_NAND, text);
        if (f->need == DM_NEED_SETTINGS)
            continue;
        phrase(text, sizeof(text), "NAND: %s %s", short_name(f->path), k_state[f->state]);
        fix_item *it = fix_add(FIX_TIP, ST_FAIL, SEC_NAND, text);
        phrase(it->problem, sizeof(it->problem),
               f->need == DM_NEED_START
                   ? "The essential system file %s is %s. The DSi's own menu does not start without it."
                   : "The font file %s is %s. The DSi's own menu starts without it, but System Settings and other programs "
                     "in it stop with an error.",
               f->path, k_state[f->state]);
        // HWINFO_S and HWINFO_N are made for one console only; the font and the certificates are Nintendo's
        dm_strlcpy(it->plan,
                   strstr(f->path, "HWINFO")
                       ? "This file is unique to each console, so DS Medic cannot rebuild it. Restore a NAND "
                         "backup made before the problem (for example with SafeNANDManager), or ask for help "
                         "with your DS Medic report."
                       : "DS Medic has no copy of this file to rebuild it from. Restore a NAND backup made "
                         "before the problem (for example with SafeNANDManager), or ask for help with your DS "
                         "Medic report.",
                   sizeof(it->plan));
    }
    if (ns == 2)
        build_settings(n, rw, settings);
}

static void build_nand(void)
{
    dm_nand *n = A.nand;
    bool rw = nand_tools_on() && !n->is_3ds && n->mbr_layout_ok;
    if (n->main_rc == DM_FAT_OK && n->main_fatdiff > 0)
    {
        cover(SEC_NAND, "FAT copies differ in");
        fix_item *it = fix_add(rw ? FIX_NAND_FATSYNC : FIX_TIP, ST_WARN, SEC_NAND, "NAND: FAT copies differ");
        phrase(it->problem, sizeof(it->problem),
               "The two copies of the file allocation table (FAT) on the NAND's system partition differ in %ld "
               "{1?sector|sectors}. The DSi uses the first copy; if that one is damaged, files can be damaged too.",
               (long)n->main_fatdiff);
        if (rw)
            phrase(it->plan, sizeof(it->plan),
                   "Check the system partition through each FAT copy, keep the copy that gives the more "
                   "consistent file system (the first one when they are equally good) and copy it over the other "
                   "copy. No file is changed.");
        else
            nand_advice(it, "The DSi uses the first copy, so it usually works as before. Make a NAND backup now (More "
                            "repair tools) and keep it on a PC.");
    }
    if (n->photo_rc == DM_FAT_OK && n->photo_fatdiff > 0)
    {
        cover(SEC_NAND, "Photo FAT copies differ");
        fix_item *it =
            fix_add(rw ? FIX_NAND_PHOTO_FATSYNC : FIX_TIP, ST_WARN, SEC_NAND, "NAND photo area: FAT copies differ");
        phrase(it->problem, sizeof(it->problem),
               "The two FAT copies of the NAND's photo partition differ in %ld {1?sector|sectors}. Photos saved there could "
               "be damaged.",
               (long)n->photo_fatdiff);
        if (rw)
            dm_strlcpy(it->plan,
                       "Check the photo partition through each FAT copy, keep the better copy (the first one when "
                       "they are equally good) and copy it over the other one. No photo is changed.",
                       sizeof(it->plan));
        else
            nand_advice(it, "Save your photos: More repair tools copies them to the card.");
    }
    build_nand_files(n, rw);
}

static void build_card(void)
{
    dm_storage *st = A.stor;
    const char *dev = app_on_dsi_sd() ? "SD card" : "Card";
    char title[48];
    if (st->fatdiff > 0)
    {
        cover(SEC_STORAGE, "FAT copies differ in");
        phrase(title, sizeof(title), "%s: FAT copies differ", dev);
        fix_item *it = fix_add(FIX_CARD_FATSYNC, ST_WARN, SEC_STORAGE, title);
        phrase(it->problem, sizeof(it->problem),
               "The two copies of the file allocation table (FAT) differ in %ld {1?sector|sectors}. Usually left behind "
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
        phrase(title, sizeof(title), "%s: not safely removed", dev);
        fix_item *it = fix_add(FIX_CARD_DIRTY, ST_WARN, SEC_STORAGE, title);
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
        phrase(title, sizeof(title), "%s: FSInfo damaged", dev);
        fix_item *it = fix_add(FIX_CARD_FSINFO, ST_WARN, SEC_STORAGE, title);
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
        phrase(title, sizeof(title), "%s: backup boot sector", dev);
        fix_item *it = fix_add(FIX_CARD_BACKUPBOOT, ST_WARN, SEC_STORAGE, title);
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
        cover(SEC_STORAGE, "lost cluster");
        phrase(title, sizeof(title), "%s: lost clusters", dev);
        fix_item *it = fix_add(FIX_CARD_LOST, ST_WARN, SEC_STORAGE, title);
        char a[16];
        dm_fmt_size(a, sizeof(a), (uint64_t)st->chk.lost_clusters * st->v.cluster_bytes);
        phrase(it->problem, sizeof(it->problem),
               "%lu {1?cluster|clusters} (%s) marked as used {1?belongs|belong} to no file or folder: left behind by a "
               "crash or a power loss. {1?It wastes|They waste} space.",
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
    fix_item *it = fix_add(FIX_CARD_JUNK, ST_WARN, SEC_STORAGE,
                         app_on_dsi_sd() ? "SD card: macOS junk files" : "Card: macOS junk files");
    if (j->dirs)
        phrase(it->problem, sizeof(it->problem),
               "A Mac left %lu hidden {1?file|files} and %lu {2?folder|folders} on the card (._ files, .DS_Store, Trash and "
               "Spotlight folders). Some menus list them as games that do not start.",
               (unsigned long)j->files, (unsigned long)j->dirs);
    else
        phrase(it->problem, sizeof(it->problem),
               "A Mac left %lu hidden {1?file|files} on the card: ._ files and .DS_Store files. Some menus list them as "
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
        dm_strlcpy(g_file_lines[g_nfile], l->text, sizeof(g_file_lines[0]));
        phrase_known(g_file_lines[g_nfile++], dm_line_shown(l, NULL));
        fail |= l->status == ST_FAIL;
    }
    app_server_info srv;
    char why[200];
    if (!g_nfile || !app_server(&srv, why, sizeof(why)))
        return; // without a server they stay tips
    for (int i = 0; i < g_nfile; i++)
        cover(SEC_SETUP, g_file_lines[i]);
    fix_item *it = fix_add(FIX_CARD_FILES, fail ? ST_FAIL : ST_WARN, SEC_SETUP,
                         app_on_dsi_sd() ? "SD card: missing or damaged files" : "Card: missing or damaged files");
    phrase(it->problem, sizeof(it->problem), "The Setup Check found %d file {1?problem|problems}:", g_nfile);
    for (int i = 0; i < g_nfile; i++)
        phrase_add(it->problem, sizeof(it->problem), "%s %s", i ? ";" : "", g_file_lines[i]);
    dm_strlcpy(it->plan,
               "Get new copies from the DS Medic server: its tools list says which file fixes which problem. Each "
               "download is checked (size and SHA-1) before it goes on the card, an old copy is kept as .bak, and "
               "the new file is read back.",
               sizeof(it->plan));
}

// The settings in the firmware chip. A DSi or 3DS has its own settings on the
// NAND and writes the ones for DS games into this chip itself, so there is
// nothing to repair from outside.
static void build_firmware_dsi(int damaged)
{
    cover(SEC_FIRMWARE, "One settings copy is damaged");
    cover(SEC_FIRMWARE, "Both user settings copies are corrupt");
    fix_item *it = fix_add(FIX_TIP, ST_WARN, SEC_FIRMWARE, "Settings for DS games damaged");
    dm_strlcpy(it->problem,
               damaged == 1 ? "One of the two copies of the settings for DS games (name, language, touch calibration) has a "
                              "bad checksum. DS games use the other one."
                            : "Both copies of the settings for DS games (name, language, touch calibration) have a bad "
                              "checksum.",
               sizeof(it->problem));
    dm_strlcpy(it->plan,
               A.con.is_3ds ? "Save them again in the 3DS's own menu: System Settings > Other Settings > Profile > Nintendo DS "
                              "Profile. Choose a color there, then run this check again."
                            : "Nothing to repair by hand: the DSi writes these settings anew each time its own menu starts, one "
                              "copy at a time. Start the DSi's own menu twice, then run this check again.",
               sizeof(it->plan));
}

static void build_firmware(void)
{
    const dm_fw_info *fi = &A.fwi;
    int damaged = !fi->copy[0].crc_ok + !fi->copy[1].crc_ok;
    if (damaged && A.con.dsi_family)
        build_firmware_dsi(damaged);
    if (damaged != 1 || A.con.dsi_family)
        return;
    cover(SEC_FIRMWARE, "One settings copy is damaged");
    int bad = fi->copy[0].crc_ok ? 1 : 0;
    fix_item *it = fix_add(FIX_FW_USERCOPY, ST_WARN, SEC_FIRMWARE, "Firmware: settings copy damaged");
    phrase(it->problem, sizeof(it->problem),
           "Settings copy %c of 2 in the firmware has a bad checksum. The console uses the good copy, but if that "
           "one were damaged too, your user name, language and calibration would be lost.",
           bad ? 'B' : 'A');
    phrase(it->plan, sizeof(it->plan),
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
    if (A.con.is_3ds)
        return; // it only imitates a DS's clock: its own is set in its settings, which the tip says
    const dm_rtc_sample *a = &A.rtc_a;
    dm_datetime d;
    bool valid = dm_rtc_to_datetime(a, &d);
    char what[220] = "";
    dm_status st = ST_WARN;
#define ADD(...) phrase_add(what, sizeof(what), __VA_ARGS__)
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
    fix_item *it = fix_add(FIX_CLOCK, st, SEC_CLOCK, "Clock: wrong or reset");
    phrase(it->problem, sizeof(it->problem), "%sGames and the System Menu use this clock.", what);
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
        for (int i = 0; i < sec->nlines && g_n < FIX_MAX - 18; i++)
        {
            const dm_line *l = &sec->lines[i];
            if (l->kind != LN_TEXT || (l->status != ST_WARN && l->status != ST_FAIL) || covered(s, l->text))
                continue;
            fix_item *it = fix_add(FIX_TIP, (dm_status)l->status, s, l->text);
            phrase_known(it->title, dm_line_shown(l, NULL));
            phrase_known(l->text, dm_line_shown(l, NULL));
            phrase(it->problem, sizeof(it->problem), "%s: %s.", sec->title, l->text);
            for (int j = i + 1; j < sec->nlines && sec->lines[j].kind == LN_NOTE; j++)
            {
                phrase_known(sec->lines[j].text, dm_line_shown(&sec->lines[j], NULL));
                phrase_add(it->problem, sizeof(it->problem), " %s", sec->lines[j].text);
            }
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

int fix_list_make(void)
{
    g_n = 0;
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
        fix_item *it = fix_add(FIX_PIXELS, ST_WARN, SEC_DISPLAY, "Display: stuck pixels");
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
    for (int i = 0; i < g_ndone && g_n < FIX_MAX; i++)
        g_list[g_n++] = g_done[i];
    fix_add(FIX_RECHECK, ST_NONE, -1, "Run the checks again");
    fix_add(FIX_MORE, ST_NONE, -1, "More repair tools");
#ifdef DM_SIM
    // every text has to fit where fix_detail() shows it (the simulator reports text that is cut off)
    for (int i = 0; i < g_n; i++)
    {
        char tmp[12][64], sl[2][64];
        const fix_item *it = &g_list[i];
        int ns, nl = fix_detail_lines(it, sl, &ns);
        ui_wrap(it->problem, 38, tmp, nl);
        ui_wrap(it->plan, 40, tmp, 9);
    }
#endif
    // stable sort by group
    for (int i = 1; i < g_n; i++)
    {
        fix_item t = g_list[i];
        int j = i - 1;
        while (j >= 0 && g_list[j].order > t.order)
        {
            g_list[j + 1] = g_list[j];
            j--;
        }
        g_list[j + 1] = t;
    }
    return g_n;
}

const fix_item *fix_list_at(int i)
{
    return &g_list[i];
}

void fix_list_count(int *repairs, int *tips, int *done)
{
    *repairs = *tips = *done = 0;
    for (int i = 0; i < g_n; i++)
    {
        *repairs += g_list[i].kind < FIX_REPAIR_END;
        *tips += g_list[i].kind == FIX_TIP;
        *done += g_list[i].kind == FIX_DONE;
    }
}

int fix_list_files(const char *lines[], int max)
{
    int n = DM_MIN(g_nfile, max);
    for (int i = 0; i < n; i++)
        lines[i] = g_file_lines[i];
    return n;
}

void fix_list_done(const fix_item *it, const char *result)
{
    if (g_ndone == DONE_MAX) // the oldest one goes
        memmove(g_done, g_done + 1, sizeof(g_done[0]) * --g_ndone);
    fix_item *d = &g_done[g_ndone++];
    *d = *it;
    d->kind = FIX_DONE;
    d->st = ST_PASS;
    d->order = 4;
    dm_strlcpy(d->plan, result, sizeof(d->plan));
}

void fix_list_pixels_done(void)
{
    A.pixels_reported = false;
    g_pixels_fixed = true;
}

// ---------------------------------------------------------------------------

bool fix_is_nand(fix_kind k)
{
    return k == FIX_NAND_FATSYNC || k == FIX_NAND_PHOTO_FATSYNC || k == FIX_NAND_TWIN;
}

bool fix_is_card(fix_kind k)
{
    return k >= FIX_CARD_FATSYNC && k <= FIX_CARD_LOST;
}

bool fix_is_experimental(fix_kind k)
{
    return fix_is_nand(k) || fix_is_card(k) || k == FIX_FW_USERCOPY;
}
