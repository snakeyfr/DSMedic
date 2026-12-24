// DS Medic - Repair Mode: the list of problems.
//
// Looks through the results of the checks. What DS Medic can repair gets a
// repair, and every other warning or failure gets advice from the fixes list
// (online/help_list.c). EXPERIMENTAL repairs are only offered when they are
// turned on in Settings; until then their problems get advice like the others.
// fix_list_make() has the order in which that happens.
// SPDX-License-Identifier: MIT
#include "repairmode.h"
#include "fatfix.h"
#include "lang.h"

#include <stdio.h>
#include <string.h>

#define FIX_MAX 48
#define DONE_MAX 12

static fix_item g_list[FIX_MAX];
static int g_n;
static fix_item g_done[DONE_MAX]; // repairs made in this session
static int g_ndone;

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
    return it;
}

// Where an item stands in the list: repairs, then advice, the worst first.
static int place(const fix_item *it)
{
    if (it->kind > FIX_DONE)
        return 6; // "Run the checks again", "More repair tools"
    if (it->kind == FIX_DONE)
        return 5;
    if (it->st == ST_INFO)
        return 4; // nothing is wrong
    return (it->kind == FIX_TIP ? 2 : 0) + (it->st == ST_FAIL ? 0 : 1);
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
               "%s\n\nDS Medic has an experimental repair for it, which is turned off: Settings > Experimental tools.",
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
                   "Copy the first FAT, which the DSi uses, over the other one. Only if the file system has fewer "
                   "errors with the other copy, that one is kept instead. No file is changed.");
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

// The card's file system. A PC can repair all of this, and the advice says how;
// DS Medic's own repairs are EXPERIMENTAL.
static void build_card(void)
{
    dm_storage *st = A.stor;
    if (!experimental_on())
        return;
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
                   "Copy the first FAT, which every console uses, over the other one. Only if the file system has "
                   "fewer errors with the other copy, that one is kept instead. No file is changed.",
                   sizeof(it->plan));
    }
    // the mark that Linux leaves in the boot sector is left alone, as the boot sector is
    if (st->dirty_known && !st->clean && !(st->v.boot_flags & 1))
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

// The hidden files that a Mac leaves on a card do no harm: this is an offer, not
// a problem. TWiLight Menu++ and Pico Launcher do not show them; users of
// r/flashcarts report flashcart menus that take them for games.
static void build_junk(void)
{
    const dm_junkscan *j = &A.junk;
    fix_item *it = fix_add(FIX_CARD_JUNK, ST_INFO, SEC_STORAGE,
                           app_on_dsi_sd() ? "SD card: files from a Mac" : "Card: files from a Mac");
    if (j->dirs)
        phrase(it->problem, sizeof(it->problem),
               "A Mac left %lu hidden {1?file|files} and %lu {2?folder|folders} on the card (._ files, .DS_Store, Trash and "
               "Spotlight folders). A DS does not need them. Some flashcart menus show the ._ files as extra games.",
               (unsigned long)j->files, (unsigned long)j->dirs);
    else
        phrase(it->problem, sizeof(it->problem),
               "A Mac left %lu hidden {1?file|files} on the card: ._ files and .DS_Store files. A DS does not need them. "
               "Some flashcart menus show the ._ files as extra games.",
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

// "The Setup Check found 5 file problems: ...; ...; and 3 more", as many as the detail screen has room for.
static void name_files(fix_item *it)
{
    char lines[12][64], safety[2][64];
    int ns, room = fix_detail_lines(it, safety, &ns);
    for (int named = g_nfile; named > 0; named--)
    {
        phrase(it->problem, sizeof(it->problem), "The Setup Check found %d file {1?problem|problems}:", g_nfile);
        for (int i = 0; i < named; i++)
            phrase_add(it->problem, sizeof(it->problem), "%s %s", i ? ";" : "", g_file_lines[i]);
        if (named < g_nfile)
        {
            phrase_add(it->problem, sizeof(it->problem), "%s ", ";");
            phrase_add(it->problem, sizeof(it->problem), "and %d more", g_nfile - named);
        }
        bool whole = strlen(it->problem) + 1 < sizeof(it->problem);
        if (whole && ui_wrap_typed(tr(it->problem), 38, lines, DM_ARRAY_LEN(lines)) <= room)
            return;
    }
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
    name_files(it);
    dm_strlcpy(it->plan,
               "Get new copies from the DS Medic server: its tools list says which file fixes which problem. Each "
               "download is checked (size and SHA-1) before it goes on the card, an old copy is kept as .bak, and "
               "the new file is read back.",
               sizeof(it->plan));
}

// The settings in the firmware chip. A DSi or 3DS has its own settings on the
// NAND and writes the ones for DS games into this chip itself, so there is
// nothing to repair from outside. A DS writes over the damaged copy the next
// time the settings are saved in its menu: that is the advice while the
// EXPERIMENTAL repair is turned off.
static void build_firmware(void)
{
    const dm_fw_info *fi = &A.fwi;
    int damaged = !fi->copy[0].crc_ok + !fi->copy[1].crc_ok;
    if (damaged != 1 || A.con.dsi_family || !experimental_on())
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

static void build_clock(void)
{
    if (A.con.is_3ds)
        return; // it only imitates a DS's clock: its own is set in its settings, which the tip says
    const dm_rtc_sample *a = &A.rtc_a;
    dm_datetime d;
    char what[220] = "";
    dm_status st = ST_WARN;
#define ADD(...) phrase_add(what, sizeof(what), __VA_ARGS__)
    if (!dm_rtc_to_datetime(a, &d))
    {
        ADD("The clock holds an impossible date or time. ");
        st = ST_FAIL;
        cover(SEC_CLOCK, "an impossible date or time");
    }
    else if (d.year == 2000 && d.mon == 1 && d.day == 1)
    {
        ADD("The clock was reset: it shows 2000-01-01. ");
        cover(SEC_CLOCK, "The clock was reset");
    }
    else if (d.year < app_build_year())
    {
        ADD("The clock is set to %d. ", d.year);
        cover(SEC_CLOCK, "before this DS Medic was made");
    }
    if (a->stat1 & 0x80)
    {
        ADD("Its chip had no power and was reset. ");
        cover(SEC_CLOCK, "had no power and was reset");
    }
    if (a->stat1 & 0x40)
    {
        ADD("The power of its chip was too low for a while. ");
        cover(SEC_CLOCK, "power was too low for a while");
    }
    if (a->stat2 & 0x80)
    {
        ADD("Its chip is in its test mode. ");
        cover(SEC_CLOCK, "is in its test mode");
    }
#undef ADD
    if (!what[0])
        return;
    fix_item *it = fix_add(FIX_CLOCK, st, SEC_CLOCK, "Clock: wrong or reset");
    phrase(it->problem, sizeof(it->problem), "%sGames and the console's own menu use this clock.", what);
    dm_strlcpy(it->plan,
               "You choose the date and time on the next screen. DS Medic then sets the clock (24-hour mode), clears "
               "the power-loss flags and turns test mode off, reads it back and checks that it keeps counting. If "
               "it does not, the old settings are put back.",
               sizeof(it->plan));
}

// Dots on the screen, as the user saw them in the display test. Nintendo support
// page 4649 on them; that flashing colours help is only known from people's reports.
static void build_dots(void)
{
    cover(SEC_DISPLAY, "Stuck or dark dots");
    if (A.dots == DOTS_GONE)
        return;
    fix_item *it = fix_add(FIX_PIXELS, ST_WARN, SEC_DISPLAY, "Display: stuck or dark dots");
    dm_strlcpy(it->problem,
               "You saw stuck or dark dots in the display test. One or two are common on LCD screens and do not get more, "
               "says Nintendo.",
               sizeof(it->problem));
    dm_strlcpy(it->plan,
               "The Stuck Pixel Fixer flashes quickly changing colours over the dots for 5 to 30 minutes. Some people say "
               "that this freed a stuck dot, but there is no proof that it helps. Only a new screen surely removes the "
               "dots. Nothing on the console is changed.",
               sizeof(it->plan));
}

// The notes below line i of the results, one sentence after the other.
static void add_notes(fix_item *it, const dm_section *sec, int i)
{
    for (int j = i + 1; j < sec->nlines && sec->lines[j].kind == LN_NOTE; j++)
    {
        const char *note = sec->lines[j].text;
        size_t n = strlen(note);
        phrase_known(note, dm_line_shown(&sec->lines[j], NULL));
        phrase_add(it->problem, sizeof(it->problem), n && strchr(".!?:", note[n - 1]) ? " %s" : " %s.", note);
    }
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
            add_notes(it, sec, i);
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

#ifdef DM_SIM
// The simulator reports texts that are cut off where fix_detail() shows them,
// and words of cover() that are in no result line any more.
static void check_list(void)
{
    for (int i = 0; i < g_n; i++)
    {
        char tmp[12][64], sl[2][64];
        const fix_item *it = &g_list[i];
        int ns, nl = fix_detail_lines(it, sl, &ns);
        ui_wrap(it->problem, 38, tmp, nl);
        ui_wrap(it->plan, 40, tmp, 9);
    }
    for (int i = 0; i < g_ncov; i++)
    {
        const dm_section *s = &A.sec[g_cov[i].sec];
        bool found = false;
        for (int k = 0; k < s->nlines; k++)
            found |= strstr(s->lines[k].text, g_cov[i].needle) != NULL;
        if (!found && !s->lost)
            plat_text_issue("not in the results", SCR_BOT, 0, 0, g_cov[i].needle);
    }
}
#endif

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
    if (A.dots != DOTS_NONE && A.sec[SEC_DISPLAY].ran)
        build_dots();
    build_tips();
    for (int i = 0; i < g_ndone && g_n < FIX_MAX; i++)
        g_list[g_n++] = g_done[i];
    fix_add(FIX_RECHECK, ST_NONE, -1, "Run the checks again");
    fix_add(FIX_MORE, ST_NONE, -1, "More repair tools");
#ifdef DM_SIM
    check_list();
#endif
    // stable sort by place
    for (int i = 1; i < g_n; i++)
    {
        fix_item t = g_list[i];
        int j = i - 1;
        while (j >= 0 && place(&g_list[j]) > place(&t))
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
        const fix_item *it = &g_list[i];
        if (it->kind == FIX_DONE)
            (*done)++;
        else if (it->kind == FIX_TIP || it->kind == FIX_PIXELS) // the pixel fixer may help or not
            (*tips)++;
        else if (it->kind < FIX_REPAIR_END && it->st != ST_INFO)
            (*repairs)++;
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
    dm_strlcpy(d->plan, result, sizeof(d->plan));
}

void fix_list_pixels_done(void)
{
    if (A.dots == DOTS_SEEN)
        A.dots = DOTS_GONE;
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
