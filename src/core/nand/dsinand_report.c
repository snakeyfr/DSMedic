// DS Medic - the DSi's NAND: what the check found, in words.
//
// How bad something is goes by what the DSi's own menu does with it (dm_need
// in dsinand.h).
// SPDX-License-Identifier: MIT
#include "dsinand.h"
#include "lang.h"

#include <stdio.h>
#include <string.h>

#include "console.h"

// The system's own files: a line for each one that is not as it should be,
// then what that means for the DSi.
static void report_files(const dm_nand *n, dm_section *h)
{
    static const char *const k_bad[] = { NULL, "Missing: %s", "Blank/erased: %s", "Damaged: %s", "Partly damaged: %s" };
    int needed = 0, partly = 0, bad[4] = { 0 };
    sec_head(h, "Essential system files");
    for (int i = 0; i < n->nsys; i++)
    {
        const dm_sysfile *f = &n->sys[i];
        if (f->need == DM_NEED_NONE)
            continue;
        needed++;
        if (f->state == DM_FILE_GOOD)
            continue;
        if (!dm_sysfile_bad(f))
        {
            partly++;
            sec_info(h, k_bad[f->state], f->path);
            sec_note(h, "The DSi's own menu does not need the damaged part.");
            continue;
        }
        bad[f->need]++;
        if (f->need == DM_NEED_SETTINGS)
            sec_warn(h, k_bad[f->state], f->path);
        else
            sec_fail(h, k_bad[f->state], f->path);
    }
    if (bad[DM_NEED_START])
        sec_note(h, bad[DM_NEED_START] == 1 ? "The DSi's own menu does not start without this file."
                                            : "The DSi's own menu does not start without these files.");
    if (bad[DM_NEED_PROGRAMS])
        sec_note(h, "Without the font file, System Settings and other programs of the DSi stop with an error.");
    if (bad[DM_NEED_SETTINGS] == 1)
        sec_note(h, "The DSi has its settings twice, and writes both files anew when you open System Settings.");
    else if (bad[DM_NEED_SETTINGS])
        sec_note(h, "Without both files the DSi starts its first-time setup. Games and photos stay.");
    if (!partly && !bad[DM_NEED_START] && !bad[DM_NEED_PROGRAMS] && !bad[DM_NEED_SETTINGS])
        sec_pass(h, "All %d essential files are fine", needed);
}

static void report_titles(const dm_nand *n, dm_section *h)
{
    enum
    {
        SHOWN = 6 // so many damaged titles of each kind get a line
    };
    sec_head(h, "Installed titles");

    // what every DSi comes with, but is not there at all
    int stops = 0;
    dm_need need;
    const char *name;
    for (int i = 0; (name = dm_nand_builtin(i, &need)) != NULL; i++)
    {
        if (!((n->gone >> i) & 1))
            continue;
        if (need == DM_NEED_START)
        {
            stops++;
            if (i == 0)
                sec_fail(h, "System Menu (launcher) title not found");
            else
                sec_fail(h, "%s title not found", name);
        }
        else if (need == DM_NEED_PROGRAMS)
            sec_warn(h, "%s is not installed", name);
        else
            sec_info(h, "%s is not installed", name);
    }

    int sys_ok = 0, sys_bad = 0, user_ok = 0, user_bad = 0, unchecked = 0, no_ticket = 0, homebrew = 0;
    for (int i = 0; i < n->ntitles; i++)
    {
        const dm_title *t = &n->titles[i];
        bool half;
        const char *why = dm_title_problem(t, &half);
        if (t->backup && !why)
            continue; // see report_unlaunch()
        homebrew += t->homebrew;
        if (!why && !t->hash_checked && !t->in_tmd)
            unchecked++;
        if (why && t->is_system)
        {
            // The DSi's own menu stops at a built-in title that it cannot even look at, but it does not miss the
            // cartridge whitelist (HNH).
            bool whitelist = (t->tid_low >> 8) == 0x484E48;
            stops += half && !whitelist;
            sys_bad++;
            if (sys_bad <= SHOWN && whitelist)
                sec_warn(h, "%s: %s", t->name, why);
            else if (sys_bad <= SHOWN)
                sec_fail(h, "%s: %s", t->name, why);
        }
        else if (why)
        {
            user_bad++;
            if (user_bad <= SHOWN)
                sec_warn(h, "%s: %s", t->name, why);
        }
        else if (t->is_system)
            sys_ok++;
        else
            user_ok++;
        if (!why && t->ticket_missing)
        {
            no_ticket++;
            if (no_ticket <= SHOWN && !n->unl.installed)
                sec_warn(h, "%s: ticket missing", t->name);
        }
    }
    if (stops)
        sec_note(h, stops == 1 ? "Without this title the DSi's own menu stops with an error."
                               : "Without these titles the DSi's own menu stops with an error.");
    if (no_ticket && n->unl.installed)
    {
        sec_info(h, "%d {1?title has|titles have} no ticket", no_ticket);
        sec_note(h, "With Unlaunch the DSi's menu starts titles without a ticket too.");
    }
    else if (no_ticket)
        sec_note(h, "The DSi's own menu does not start a title without its ticket.");
    if (sys_bad == 0 && n->n_system)
        sec_pass(h, "%d system titles OK%s", sys_ok, unchecked ? "" : " (SHA-1 verified)");
    if (n->n_dsiware)
        sec_kv(h, user_bad ? ST_NONE : ST_PASS, "DSiWare", "%d installed, %d OK, %d damaged", n->n_dsiware, user_ok,
               user_bad);
    // README of NAND Title Manager: homebrew "without a legit TMD" needs Unlaunch with its launcher patches
    if (homebrew && n->unl.installed)
        sec_info(h, "%d {1?homebrew title|homebrew titles}, not signed by Nintendo", homebrew);
    else if (homebrew)
    {
        sec_warn(h, "%d {1?homebrew title|homebrew titles}, but no Unlaunch", homebrew);
        sec_note(h, "Titles that Nintendo did not sign only start with Unlaunch.");
    }
    if (unchecked)
        sec_note(h, "%d {1?title|titles} checked by size only.", unchecked);
}

// Which kind of install it is does not matter to the user; whether the DSi starts does.
static void report_unlaunch(const dm_nand *n, dm_section *h)
{
    sec_head(h, "Brick protection");
    if (n->unl.installed && n->unl.version[0])
        sec_pass(h, "Unlaunch %s is installed", n->unl.version);
    else if (n->unl.installed)
        sec_pass(h, "Unlaunch is installed");
    else if (n->unl.kept)
    {
        sec_pass(h, "Unlaunch is kept as a backup launcher");
        sec_note(h, "The DSi only starts it when its own menu is missing or damaged.");
    }
    else if (n->launcher >= 0 && n->titles[n->launcher].tmd_ok)
    {
        sec_info(h, "Unlaunch is not installed");
        sec_note(h, "Without Unlaunch a NAND problem can brick the console. Keep a NAND backup on your PC.");
    }
    if (n->backup >= 0 && n->titles[n->backup].in_tmd && !n->unl.installed && !n->unl.kept)
        sec_info(h, "Another program is in the backup launcher's folder");
    if (n->backup_stops_menu)
    {
        sec_fail(h, "This System Menu does not start next to a backup launcher");
        sec_note(h, "Only version 1.4.2 has this fault (China and Korea: 1.4.3). The folder is /title/00030017/484e4141.");
    }
    if (n->unl.installed && n->unl.unprotected)
    {
        sec_warn(h, "Unlaunch's file is not write-protected");
        sec_note(h, "The DSi's own tools could delete it, says Unlaunch's page. The DSi would then no longer start.");
    }
}

static void mask_serial(const char *in, char *out, size_t len, bool privacy)
{
    if (!privacy)
    {
        dm_strlcpy(out, in, len);
        return;
    }
    size_t l = strlen(in), o = 0;
    for (size_t i = 0; i < l && o + 1 < len; i++)
        out[o++] = i < 2 ? in[i] : '*';
    out[o] = '\0';
}

static void report_size_and_table(const dm_nand *n, dm_section *h)
{
    char size[24];
    uint32_t sec = n->total_sectors;
    sec_head(h, "Partitions");
    dm_fmt_size(size, sizeof(size), (uint64_t)sec * 512);
    if (sec == 0)
        sec_info(h, "eMMC size unknown");
    else if (sec == DM_DSI_NAND_240 || sec == DM_DSI_NAND_245)
        sec_pass(h, "eMMC size %s (standard)", size);
    else
        sec_info(h, "eMMC size %s (non-standard)", size);

    if (!n->mbr_ok)
        sec_fail(h, "Partition table unreadable (no 55AA signature)");
    else if (!n->mbr_layout_ok)
    {
        sec_fail(h, "Partition table differs from the DSi layout");
        sec_note(h, "The DSi's own menu does not start with a damaged partition table.");
    }
    else
        sec_pass(h, "Partition table matches the DSi layout");
    if (n->mbr_ok && !n->boot_code_zero)
        sec_info(h, "The boot area of the partition table is not empty"); // the DSi starts all the same
}

// A table that cannot be read. counted: one of the two could be read to its end. diff: of the two, -1 = not compared.
static void report_unread_table(const dm_fat *v, bool counted, int32_t diff, const char *partition, dm_section *h)
{
    if (!counted)
    {
        sec_fail(h, "%s: the file table cannot be read", partition);
        sec_note(h, "So files can be called damaged here although nothing happened to them.");
    }
    else if (v->active_copy)
    {
        sec_fail(h, "%s: the first file table cannot be read", partition);
        sec_note(h, "The files were looked up in the second one, so what is said about them is right. But the DSi itself "
                    "uses the first one.");
    }
    else if (diff == -1 && v->io_errors)
        sec_warn(h, "%s: the second file table cannot be read", partition);
}

static void report_main_fat(const dm_nand *n, dm_section *h)
{
    if (n->main_fatdiff > 0)
    {
        sec_warn(h, "FAT copies differ in %ld {1?sector|sectors}", (long)n->main_fatdiff);
        // nandio.c in the newer Unlaunch installer, and the troubleshooting page of dsi.cfw.guide. That the DSi uses
        // the first one: its menu does not start when that is empty (SOURCES.md, "Repairs")
        sec_note(h, "Some homebrew tools only write the first copy, which is the one that the DSi uses.");
    }
    else if (n->main_fatdiff == 0)
        sec_pass(h, "Both FAT copies are identical");
    report_unread_table(&n->main, n->main_usage_ok, n->main_fatdiff, "System partition", h);
    if (!n->main_usage_ok)
        return;
    char size[24];
    uint64_t left = (uint64_t)n->main_usage.free_clusters * n->main.cluster_bytes;
    dm_fmt_size(size, sizeof(size), left);
    // the DSi's menu counts in blocks of 128 KB
    sec_info(h, "%s free (%lu blocks)", size, (unsigned long)(left / (128 * 1024)));
    if (n->main_usage.bad_clusters)
        sec_warn(h, "%lu {1?cluster|clusters} marked bad", (unsigned long)n->main_usage.bad_clusters);
}

static void report_main_partition(const dm_nand *n, dm_section *h)
{
    if (n->main_rc != DM_FAT_OK)
    {
        sec_fail(h, "System partition (twln) cannot be read");
        sec_note(h, "Error %d. The console may be bricked or the NAND keys are wrong (non-DSi console?).", n->main_rc);
        return;
    }
    sec_pass(h, "System partition mounts (%s)", dm_fs_name(n->main.type));
    report_main_fat(n, h);
    if (n->main_chk_ran)
    {
        sec_head(h, "System partition structure");
        dm_chk_report(&n->main_chk, h);
    }

    report_files(n, h);
    if (n->hwinfo_ok)
        sec_pass(h, "HWINFO_S: region %s, launcher %08lX", dm_region_name(n->region), (unsigned long)n->launcher_tid);
    if (n->sysver[0])
        sec_kv(h, ST_NONE, "System version", "%s", n->sysver);
    report_titles(n, h);
    report_unlaunch(n, h);
}

static void report_photo_partition(const dm_nand *n, dm_section *h)
{
    if (n->photo_rc != DM_FAT_OK)
    {
        sec_warn(h, "Photo partition (twlp) cannot be read");
        return;
    }
    sec_pass(h, "Photo partition mounts (%lu photos)", (unsigned long)n->photo_count);
    if (n->photo_fatdiff > 0)
        sec_warn(h, "Photo FAT copies differ (%ld sectors)", (long)n->photo_fatdiff);
    report_unread_table(&n->photo, n->photo_usage_ok, n->photo_fatdiff, "Photo partition", h);
    if (n->photo_chk_ran)
    {
        sec_head(h, "Photo partition structure");
        dm_chk_report(&n->photo_chk, h);
    }
}

static void info_identity(const dm_nand *n, dm_section *info, bool privacy)
{
    char text[24];
    dm_fmt_size(text, sizeof(text), (uint64_t)n->total_sectors * 512);
    sec_kv(info, ST_NONE, "eMMC size", "%s (%lu sectors)", text, (unsigned long)n->total_sectors);
    if (n->hwinfo_ok)
    {
        char letter = n->region_letter >= 0x20 && n->region_letter < 0x7F ? n->region_letter : '?';
        mask_serial(n->serial, text, 16, privacy);
        sec_kv(info, ST_NONE, "Region", "%s (%u, '%c')", dm_region_name(n->region), n->region, letter);
        sec_kv(info, ST_NONE, "Serial", "%s", text);
        sec_kv(info, ST_NONE, "Launcher TID", "00030017-%08lX", (unsigned long)n->launcher_tid);
    }
    sec_kv(info, ST_NONE, "System version", "%s", n->sysver[0] ? n->sysver : "unknown");
}

static void info_partitions(const dm_nand *n, dm_section *info)
{
    static const char *const k_name[] = { "Partition 0", "Partition 1", "Partition 2", "Partition 3" };
    char a[24], b[24];
    for (int i = 0; i < 4; i++)
    {
        const dm_mbr_part *p = &n->mbr.p[i];
        if (!p->type)
            continue;
        dm_fmt_size(a, sizeof(a), (uint64_t)p->sectors * 512);
        sec_kv(info, ST_NONE, k_name[i], "%02X @%06lX %s", p->type, (unsigned long)p->lba, a);
    }
    if (n->main_rc == DM_FAT_OK && n->main_usage_ok)
    {
        dm_fmt_size(a, sizeof(a), (uint64_t)n->main_usage.free_clusters * n->main.cluster_bytes);
        dm_fmt_size(b, sizeof(b), (uint64_t)n->main.num_clusters * n->main.cluster_bytes);
        sec_kv(info, ST_NONE, "twln free", "%s of %s", a, b);
    }
    if (n->photo_rc == DM_FAT_OK && n->photo_usage_ok)
    {
        dm_fmt_size(a, sizeof(a), (uint64_t)n->photo_usage.free_clusters * n->photo.cluster_bytes);
        dm_fmt_size(b, sizeof(b), (uint64_t)n->photo.num_clusters * n->photo.cluster_bytes);
        sec_kv(info, ST_NONE, "twlp free", "%s of %s", a, b);
    }
    sec_kv(info, ST_NONE, "Photos", "%lu", (unsigned long)n->photo_count);
}

static void info_system_files(const dm_nand *n, dm_section *info)
{
    static const char *const k_state[] = { "present, %lu bytes", "missing", "blank, %lu bytes", "damaged, %lu bytes",
                                           "partly damaged, %lu bytes" };
    sec_kv(info, ST_NONE, "Unlaunch", "%s", n->unl.kept ? "kept as a backup launcher"
                                            : !n->unl.installed ? "not installed"
                                            : n->unl.version[0] ? n->unl.version : "installed");
    sec_kv(info, ST_NONE, "dev.kp", "%s", n->devkp_present ? (n->devkp_size ? "present (real)" : "present (empty)")
                                                           : "absent");
    if (n->sysmenu_log_size)
    {
        sec_kv(info, ST_NONE, "sysmenu.log", "%lu bytes, %lu lines", (unsigned long)n->sysmenu_log_size,
               (unsigned long)n->sysmenu_log_lines);
        if (n->sysmenu_log_last[0])
            sec_note(info, "last: %s", n->sysmenu_log_last);
    }
    for (int i = 0; i < n->nsys; i++)
        sec_kv(info, ST_NONE, n->sys[i].path + 1, k_state[n->sys[i].state], (unsigned long)n->sys[i].size);
    if (n->certs.count)
    {
        char names[DM_CERTS_MAX * 12] = "";
        for (int i = 0; i < n->certs.count; i++)
            snprintf(names + strlen(names), sizeof(names) - strlen(names), " %s", n->certs.name[i]);
        sec_note(info, "in cert.sys:%s", names);
    }
}

static void info_titles(const dm_nand *n, dm_section *info)
{
    sec_kv(info, ST_NONE, "Titles", "%d system, %d DSiWare", n->n_system, n->n_dsiware);
    for (int i = 0; i < n->ntitles; i++)
    {
        const dm_title *t = &n->titles[i];
        char size[24];
        dm_fmt_size(size, sizeof(size), t->file_size);
        sec_note(info, "%08lX-%08lX v%u %s %s", (unsigned long)t->tid_high, (unsigned long)t->tid_low, t->version, size,
                 t->name);
    }
}

void dm_nand_report(const dm_nand *n, dm_section *h, dm_section *info, bool privacy)
{
    if (h && n->is_3ds)
    {
        sec_info(h, "3DS TWL NAND (NCSD) detected");
        sec_note(h, "DSi NAND checks do not apply to the 3DS.");
    }
    else if (h)
    {
        report_size_and_table(n, h);
        report_main_partition(n, h);
        report_photo_partition(n, h);
    }
    if (info && n->is_3ds)
        sec_kv(info, ST_NONE, "NAND", "3DS NCSD layout");
    else if (info)
    {
        info_identity(n, info, privacy);
        info_partitions(n, info);
        info_system_files(n, info);
        info_titles(n, info);
    }
}
