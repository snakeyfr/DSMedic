// DS Medic - the health check: runs the automatic checks one after another,
// shows their results and saves them as a report on the card.
//
//   quick_check()   Quick Health Check (on a DS: Basic Health Check)
//   full_report()   Reports > Generate Full Report: every check, then the file
//   write_report()  writes DSMedic/DSMedic_Report.txt
// SPDX-License-Identifier: MIT
#include "app.h"
#include "lang.h"

#include <stdio.h>
#include <string.h>
#include <sys/stat.h>

// ---------------------------------------------------------------------------
// quick check / full report

int quick_check_run(int *ids)
{
    int n = 0;
    A.quick_stopped = true; // until all are done. The one that was stopped is listed, as cancelled
    run_firmware();
    ids[n++] = SEC_FIRMWARE;
    run_power();
    ids[n++] = SEC_POWER;
    ids[n++] = SEC_CLOCK;
    if (!run_clock())
        return n;
    ids[n++] = SEC_MEMORY;
    if (!run_memory(false))
        return n;
    ids[n++] = SEC_STORAGE;
    if (!run_storage(false))
        return n;
    if (app_dsi())
    {
        ids[n++] = SEC_NAND;
        if (!run_nand(false))
            return n;
    }
    run_setup();
    ids[n++] = SEC_SETUP;
    run_slots();
    ids[n++] = SEC_SLOTS;
    A.quick_stopped = false;
    return n;
}

void quick_check(void)
{
    int ids[SEC_COUNT];
    int n = quick_check_run(ids);
    if (!A.quick_stopped)
        history_add(A.basic ? "Basic" : "Quick");
    repair_offer(); // problems that can be repaired: offer Repair Mode first
    results_screen(ids, n, A.basic ? "Basic Health Check" : "Quick Health Check", false);
}

void full_report(void)
{
    char why[320];
    if (app_cannot(DM_NEED_WRITE, why, sizeof(why)))
    {
        msg_box("Report not saved", why); // the report is a file: say so before the checks run
        return;
    }
    bool thorough = ask_yes_no("Generate Full Report",
                               "Run the thorough checks too?\n\nThorough mode walks every folder on the SD card and "
                               "verifies every installed title. It can take several minutes on a full card.",
                               "Thorough", "Normal");
    A.quick_stopped = false; // a stopped Full Report shows no results
    run_firmware();
    run_power();
    if (!run_clock())
        return;
    if (!run_memory(thorough))
        return;
    if (!run_storage(thorough))
        return;
    if (app_dsi() && !run_nand(thorough))
        return;
    run_setup();
    run_slots();
    build_sysinfo();
    history_add("Full");
    if (write_report(true))
    {
        int ids[SEC_COUNT];
        int n = 0;
        for (int i = 0; i < SEC_COUNT; i++)
            if (A.sec[i].ran)
                ids[n++] = i;
        repair_offer();
        results_screen(ids, n, "Full Report", thorough);
    }
}

// ---------------------------------------------------------------------------
// report file

static bool file_exists(const char *p)
{
    struct stat st;
    return stat(p, &st) == 0;
}

bool write_report(bool interactive)
{
    if (!plat_root()[0])
    {
        if (interactive)
            msg_box("Report", "No writable storage was found, so the report cannot be saved.");
        return false;
    }
    char why[320];
    if (app_cannot(DM_NEED_WRITE, why, sizeof(why)))
    {
        if (interactive)
            msg_box("Report not saved", why);
        return false;
    }
    if (!A.info_built)
        build_sysinfo();
    char dir[DM_PATH_MAX], path[DM_PATH_MAX];
    snprintf(dir, sizeof(dir), "%sDSMedic", plat_root());
    mkdir(dir, 0777);
    snprintf(path, sizeof(path), "%s/DSMedic_Report.txt", dir);
    if (file_exists(path) && interactive)
    {
        int c = ask_choice3("Report already exists",
                            "A previous DSMedic_Report.txt was found on the card. What should DS Medic do?",
                            "Overwrite it", "Keep it, save new file alongside", "Cancel");
        if (c < 0)
            return false;
        if (c == 1)
        {
            for (int i = 2; i < 100; i++)
            {
                snprintf(path, sizeof(path), "%s/DSMedic_Report_%d.txt", dir, i);
                if (!file_exists(path))
                    break;
            }
        }
    }
    dm_section *list[SEC_COUNT + INFO_COUNT + 1];
    int n = 0;
    for (int i = 0; i < SEC_COUNT; i++)
        if (A.sec[i].ran)
            list[n++] = &A.sec[i];
    if (A.repairs.ran && A.repairs.nlines)
        list[n++] = &A.repairs;
    for (int i = 0; i < INFO_COUNT; i++)
        if (A.info[i].ran && A.info[i].nlines)
            list[n++] = &A.info[i];
    char when[40] = "unknown (clock not readable)";
    dm_rtc_sample now;
    if (app_rtc_sample(&now) && now.ok)
    {
        dm_datetime dt;
        if (dm_rtc_to_datetime(&now, &dt))
            snprintf(when, sizeof(when), "%04d-%02d-%02d %02d:%02d", dt.year, dt.mon, dt.day, dt.hour, dt.min);
    }
    char model[64];
    snprintf(model, sizeof(model), "%s%s%s", A.con.name, A.con.emulator[0] ? " / emulator: " : "", A.con.emulator);
    dm_report_meta m;
    memset(&m, 0, sizeof(m));
    m.edition = DM_EDITION_NAME;
    m.console = model;
    m.mode = A.hw.dsi_mode ? "DSi mode" : (A.basic ? "DS mode (Basic Health Check)" : "DS mode");
    m.datetime = when;
    m.boot = A.hw.argv0[0] ? A.hw.argv0 : "unknown";
    m.privacy = A.privacy;
    m.cached = false;
    FILE *f = fopen(path, "wb");
    bool ok = f && dm_report_write(f, &m, list, n);
    if (f && fclose(f) != 0)
        ok = false;
    if (f && !ok)
        remove(path); // cut off: the card is full
    if (ok)
    {
        dm_strlcpy(A.report_path, path, sizeof(A.report_path));
        A.report_written = true;
    }
    if (interactive)
    {
        char msg[DM_PATH_MAX + 160];
        if (ok)
            phrase(msg, sizeof(msg),
                   "Report saved to:\n%s\n\nPost this file when asking for help on forums or Reddit.%s", path,
                   A.privacy ? "\n(Serial numbers and network names are masked.)" : "");
        else
            phrase(msg, sizeof(msg), "Could not write the report to\n%s", path);
        msg_box(ok ? "Report saved" : "Report failed", msg);
    }
    return ok;
}
