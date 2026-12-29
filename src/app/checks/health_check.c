// DS Medic - the health checks: many checks one after another, their results,
// and the report on the card.
//
//   quick_check()   Quick Health Check (on a DS: Basic Health Check): the checks that need no help
//   full_checkup()  Full Check-Up: the same, and then every test that needs the user
//   full_report()   every check that needs no help, then the file
//   write_report()  writes DSMedic/DSMedic_Report.txt
// SPDX-License-Identifier: MIT
#include "app.h"
#include "catalog.h"
#include "lang.h"

#include <stdio.h>
#include <string.h>
#include <sys/stat.h>

// ---------------------------------------------------------------------------
// checks that run by themselves

// In this order. Those that are done at once come first, so that the list on the top screen fills quickly.
static const uint8_t k_quick[] = { SEC_FIRMWARE, SEC_POWER, SEC_CLOCK, SEC_MEMORY, SEC_STORAGE, SEC_NAND, SEC_SETUP,
                                   SEC_SLOTS };

// Those of them that this console can do. Returns how many.
static int quick_list(int *ids)
{
    int n = 0;
    for (unsigned i = 0; i < DM_ARRAY_LEN(k_quick); i++)
        if (check_possible(catalog_of(k_quick[i]), NULL, 0))
            ids[n++] = k_quick[i];
    return n;
}

// Runs them. false: the user stopped one. *done: how many ran, that one too, which is listed as cancelled.
static bool run_all(const int *ids, int n, bool deep, int *done)
{
    bool ok = true;
    work_plan(ids, n);
    for (*done = 0; ok && *done < n; ++*done)
        ok = catalog_of(ids[*done])->run(deep);
    work_plan(NULL, 0);
    return ok;
}

int quick_check_run(int *ids)
{
    int done;
    const int n = quick_list(ids);
    A.quick_stopped = !run_all(ids, n, false, &done);
    return done;
}

void quick_check(void)
{
    int ids[SEC_COUNT];
    const int n = quick_check_run(ids);
    if (!A.quick_stopped)
        history_add(A.basic ? "Basic" : "Quick");
    repair_offer(); // problems that can be repaired: offer Repair Mode first
    results_screen(ids, n, A.basic ? "Basic Health Check" : "Quick Health Check", false);
}

// ---------------------------------------------------------------------------
// the Full Check-Up

// The tests that need the user, in the order of a look at the console from outside to inside.
static const uint8_t k_guided[] = { SEC_DISPLAY, SEC_HINGE, SEC_TOUCH, SEC_INPUT, SEC_AUDIO, SEC_LOOP, SEC_CAMERA,
                                    SEC_WIFI, SEC_CHIPS };

static int guided_list(int *ids)
{
    int n = 0;
    for (unsigned i = 0; i < DM_ARRAY_LEN(k_guided); i++)
    {
        const check_info *c = catalog_of(k_guided[i]);
        if (c && check_possible(c, NULL, 0))
            ids[n++] = k_guided[i];
    }
    return n;
}

typedef enum
{
    DO_IT,
    SKIP_IT,
    STOP_HERE
} answer;

static answer ask_test(const check_info *c, int number, int of)
{
    char title[64], text[400];
    snprintf(title, sizeof(title), "%s", c->name);
    phrase(text, sizeof(text), "Test %d of %d\n\n%s", number, of, c->what);
    top_describe("Full Check-Up", c->icon, c->name, c->how, -1);
    const int a = ask_choice3(title, text, "Start", "Skip this one", "Stop here");
    return a < 0 ? STOP_HERE : a ? SKIP_IT : DO_IT;
}

void full_checkup(void)
{
    int ids[SEC_COUNT], guided[SEC_COUNT], done;
    const int nquick = quick_list(ids), nguided = guided_list(guided);
    char text[400];
    phrase(text, sizeof(text),
           "Good before you buy or sell a console: first the %d checks that run by themselves, then up to %d short tests "
           "where you look, listen and press. You can skip any of them.\n\nAt the end you get one list of results, and "
           "you can save it as a report.",
           nquick, nguided);
    top_describe("Full Check-Up", ICO_CHECKUP, "Full Check-Up", "Every part of the console, one after another.", -1);
    if (!ask_yes_no("Full Check-Up", text, "Start", "Back"))
        return;
    A.quick_stopped = !run_all(ids, nquick, A.set.thorough, &done);
    int n = done;
    for (int i = 0; i < nguided && !A.quick_stopped && !A.leave; i++)
    {
        const check_info *c = catalog_of(guided[i]);
        const answer a = ask_test(c, i + 1, nguided);
        A.quick_stopped = a == STOP_HERE;
        if (a != DO_IT)
            continue;
        c->run(true);
        ids[n++] = guided[i];
    }
    if (!A.quick_stopped)
        history_add("Full");
    repair_offer();
    results_screen(ids, n, "Full Check-Up", A.set.thorough);
}

// ---------------------------------------------------------------------------
// every check and the report

void full_report(void)
{
    int ids[SEC_COUNT], done;
    char why[320];
    if (app_cannot(DM_NEED_WRITE, why, sizeof(why)))
    {
        msg_box("Report not saved", why); // the report is a file: say so before the checks run
        return;
    }
    const bool thorough = ask_yes_no("Generate Full Report",
                                     "Run the thorough checks too?\n\nThorough mode walks every folder on the SD card and "
                                     "verifies every installed title. It can take several minutes on a full card.",
                                     "Thorough", "Normal");
    A.quick_stopped = false; // a stopped Full Report shows no results
    if (!run_all(ids, quick_list(ids), thorough, &done))
        return;
    build_sysinfo();
    history_add("Full");
    if (!write_report())
        return;
    int n = 0;
    for (int i = 0; i < SEC_COUNT; i++)
        if (A.sec[i].ran)
            ids[n++] = i;
    repair_offer();
    results_screen(ids, n, "Full Report", thorough);
}

// ---------------------------------------------------------------------------
// report file

typedef bool (*report_writer)(FILE *f, const dm_report_meta *m, dm_section *const *secs, int n);

static bool file_exists(const char *p)
{
    struct stat st;
    return stat(p, &st) == 0;
}

// Where the text report goes. If there is one already, the user is asked. false: the user left.
static bool report_path(char *path, size_t len)
{
    char dir[DM_PATH_MAX];
    snprintf(dir, sizeof(dir), "%sDSMedic", plat_root());
    mkdir(dir, 0777);
    snprintf(path, len, "%s/DSMedic_Report.txt", dir);
    if (!file_exists(path))
        return true;
    int c = ask_choice3("Report already exists",
                        "A previous DSMedic_Report.txt was found on the card. What should DS Medic do?",
                        "Overwrite it", "Keep it, save new file alongside", "Cancel");
    for (int i = 2; c == 1 && file_exists(path); i++)
        snprintf(path, len, "%s/DSMedic_Report_%d.txt", dir, i);
    return c >= 0;
}

// Every check that ran, the repairs of this session and the pages of System Info. Returns how many.
static int report_sections(dm_section **list)
{
    int n = 0;
    for (int i = 0; i < SEC_COUNT; i++)
        if (A.sec[i].ran)
            list[n++] = &A.sec[i];
    if (A.repairs.ran && A.repairs.nlines)
        list[n++] = &A.repairs;
    for (int i = 0; i < INFO_COUNT; i++)
        if (A.info[i].ran && A.info[i].nlines)
            list[n++] = &A.info[i];
    return n;
}

// The web page lies next to the text file, with the same name.
static void page_path(char *out, size_t len, const char *path)
{
    snprintf(out, len, "%.*s.html", (int)(strlen(path) - strlen(".txt")), path);
}

static bool save_report(const char *path, report_writer write)
{
    char when[40] = "unknown (clock not readable)", model[64];
    dm_rtc_sample now;
    dm_datetime d;
    if (app_rtc_sample(&now) && now.ok && dm_rtc_to_datetime(&now, &d))
        snprintf(when, sizeof(when), "%04d-%02d-%02d %02d:%02d", d.year, d.mon, d.day, d.hour, d.min);
    snprintf(model, sizeof(model), "%s%s%s", A.con.name, A.con.emulator[0] ? " / emulator: " : "", A.con.emulator);
    const dm_report_meta m = {
        .edition = DM_EDITION_NAME,
        .console = model,
        .mode = A.hw.dsi_mode ? "DSi mode" : (A.basic ? "DS mode (Basic Health Check)" : "DS mode"),
        .datetime = when,
        .boot = A.hw.argv0[0] ? A.hw.argv0 : "unknown",
        .privacy = A.privacy,
    };
    dm_section *list[SEC_COUNT + INFO_COUNT + 1];
    FILE *f = fopen(path, "wb");
    if (!f)
        return false;
    bool ok = write(f, &m, list, report_sections(list));
    if (fclose(f) != 0)
        ok = false;
    if (!ok)
        remove(path); // cut off: the card is full
    return ok;
}

bool write_report(void)
{
    char why[320], path[DM_PATH_MAX], page[DM_PATH_MAX], msg[DM_PATH_MAX + 240];
    if (!plat_root()[0])
    {
        msg_box("Report", "No writable storage was found, so the report cannot be saved.");
        return false;
    }
    if (app_cannot(DM_NEED_WRITE, why, sizeof(why)))
    {
        msg_box("Report not saved", why);
        return false;
    }
    if (!A.info_built)
        build_sysinfo();
    if (!report_path(path, sizeof(path)))
        return false;
    page_path(page, sizeof(page), path);
    if (!save_report(path, dm_report_write) || !save_report(page, dm_report_write_page))
    {
        phrase(msg, sizeof(msg), "Could not write the report to\n%s", path);
        msg_box("Report failed", msg);
        return false;
    }
    dm_strlcpy(A.report_path, path, sizeof(A.report_path));
    A.report_written = true;
    phrase(msg, sizeof(msg), "Report saved to:\n%s\n\nPost this file when asking for help on forums or Reddit.%s", path,
           A.privacy ? "\n(Serial numbers and network names are masked.)" : "");
    phrase_add(msg, sizeof(msg), "%s", "\nThe .html file next to it is the same for a web browser.");
    msg_box("Report saved", msg);
    return true;
}
