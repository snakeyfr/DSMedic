// DS Medic - "What's new" after an update, and the changelog.
// SPDX-License-Identifier: MIT
#include "app.h"
#include "update.h"

#include <stdio.h>
#include <string.h>

typedef struct
{
    const char *version;
    const char *when;
    const char *const *items;
} cl_version;

static const char *const k_v133[] = {
    "Three builds now: TWiLight Menu++, DSpico and Flashcart. The DSpico has its own, with everything that a DSi can "
    "do in DSi mode, and in DS mode it works as before.",
    "The Flashcart build is only for DS mode now, and smaller. When it finds itself in DSi mode, it says so and can "
    "get the right build for you.",
    "Fixed: on a DSi that runs DS Medic from its own SD card, Setup Check said that there was no card driver, and "
    "took 40 points off. It took DS Medic's own empty driver for the one of a flashcart.",
    "Run again works in the results of a health check too, and says when a check ran again, also when the result is "
    "the same as before.",
    "A new start screen with icons to tap or to choose with the + Control Pad. Every test on its own is behind "
    "All Tests, and everything you can save, send or share is behind Reports.",
    "The start screen shows which parts of the console have been checked, and how each one did.",
    "Unlocked features: whoever runs the DS Medic server can let a console try new things before everybody else. "
    "While DS Medic is online anyway, it asks if some are unlocked for this one. If they are taken back, they go "
    "away at the next check.",
    "Settings > Unlocked features turns all of that off, checks at once, and shows this console's serial number "
    "and its DS Medic ID, to become a tester.",
    "New to try for testers: test versions in Check for Updates, Health History (the scores over time, as a graph), "
    "File Check (checksums of a file, and whether it was cut off) and two more colours.",
    "Settings > Colours has a list now, and shows each colour as you go through it.",
    "About says how DS Medic was made: some of it with AI, all of it tested. It also opens the website and the "
    "GitHub page on your phone.",
    NULL,
};

static const char *const k_v132[] = {
    "Fixed: after the first online action, the next ones could fail with \"The DS Medic server did not answer\". "
    "Check for Updates found a new version, for example, but Update could not get it. This happened on home networks "
    "that use IPv6, with updates, tools, reports, feedback and the fixes list.",
    "Fixed: now and then DS Medic crashed, froze or lost the connection while it was online. Two parts of the Wi-Fi "
    "code could work on the same packets at the same time.",
    "If the connection hiccups, DS Medic tries again by itself: after a second, and then over a new Wi-Fi "
    "connection. A download that arrives damaged or cut off is fetched once more.",
    "Check for Updates stays connected for up to a minute while you decide, so Update starts at once.",
    "When something goes wrong online, DS Medic says what: the server's address could not be looked up, the server "
    "could not be reached, or it did not answer.",
    "B also cancels while DS Medic connects to the server or sends something. The screen stood still there before.",
    "Fixed: a Network Test after something else online could say that the network gives no IP address.",
    NULL,
};

static const char *const k_v131[] = {
    "Fixed: a check stopped with B could still give a result, and a wrong one. The NAND check could call healthy "
    "titles missing or damaged, the speed test and the cameras counted as failed, and the memory and audio tests as "
    "passed. A stopped Quick Health Check says that it was stopped.",
    "B stops more: the NAND check also in the middle of a large title, and the Battery Health Test while it waits for "
    "you to unplug the charger. A touch test you stop leaves your earlier result alone.",
    "The clock and the battery at the top of the screen keep up while a menu, a question or a message waits.",
    "Fixed: with more than ten checks in a list of results, the last ones were off the screen. The list scrolls now, "
    "also with the stylus.",
    "Privacy mode hides the addresses of your router and DNS server too. Turned on again, it also hides what is "
    "already in the results, so a report saved after that has no serial numbers or Wi-Fi names. What DS Medic sends "
    "never had Wi-Fi names in it.",
    "After a Network Test, the Clock check says how far off your clock is. A clock that was some minutes or days off "
    "could pass as set to another time zone.",
    "Card repairs ask for the charger when the battery is almost empty, as NAND repairs do.",
    "Smaller fixes: A in the camera test before there was a picture, texts that were cut off, temperatures below "
    "zero, the clock page with a 12-hour clock, and what DS Medic says when a report could not be saved on the card.",
    "Updates count now: when Check for Updates has installed a new version, DS Medic tells its server the version "
    "and the edition, for the download counter on its website and GitHub page. Nothing about your console is sent.",
    NULL,
};

static const char *const k_v130[] = {
    "DS Medic has its own server now, so there is nothing to set up: Upload info?, Send Feedback, Install Tools, "
    "Check online for fixes and Check for Updates just work.",
    "What you send is encrypted on the console, so only the DS Medic server can read it. As before, nothing is "
    "sent until you say so, and it is never shared or used against you. The server deletes it after 180 days.",
    "Settings > Diagnostics shows where your data goes and exactly what a report holds. \"Delete my data\" deletes "
    "every report this console sent, at once.",
    "Install Tools also has things DS Medic cannot put on the card itself, such as TWiLight Menu++ and the "
    "Unlaunch guide: their pages open on your phone with a QR code.",
    "Motherboards put right: the small DSi has two, C/TWL-CPU-01 and the later C/TWL-CPU-10 (RevA), and System "
    "Info says which one yours is and what differs. The DSi XL has only one, C/UTL-CPU-01.",
    "Fixed: on a DS or DS Lite (and a DSi in DS mode), going online a second time in one session could fail to "
    "find the access point.",
    "When something on the way blocks the DS Medic server, or a hotspot wants a login first, it says so.",
    "A server of your own still works (server= in DSMedic/settings.ini). With its server_key=, what you send to "
    "it is encrypted too.",
    NULL,
};

static const char *const k_v120[] = {
    "Diagnostics you control: at the first start DS Medic asks if it may collect basic diagnostic data to help "
    "improve the app (OK or Opt out). After a test it asks \"Upload info?\" (this won't be shared).",
    "\"Send device diagnostics info?\" button below the main menu (SELECT): connects to your access point and "
    "sends the results, errors, model, versions and serial number. Never names, messages, Wi-Fi names or "
    "addresses.",
    "See exactly what a report holds before it is sent, send one report while opted out, or show a summary as a "
    "QR code to scan with a phone.",
    "System Info shows the DSi system version (for example 1.4.5U) on the Console and Software pages.",
    "Repair Mode tips: advice for every kind of problem from a fixes list, and \"Check online for fixes\" "
    "downloads the newest list from the DS Medic server.",
    "Flashcart Edition (was the DSpico Edition): runs from over 40 flashcarts, from the DSpico, R4, Acekard 2i, "
    "DSTT and DSTWO to GBA-slot cards. Setup Check names your card, finds its menu files and lists what works with "
    "it; a test the card can't do says why, and which cards can.",
    "Boot protection for NAND repairs: from TWiLight Menu++, DS Medic can turn on autorun for itself while the "
    "repair runs, so after a power cut the console goes straight back to DS Medic to undo it. Elsewhere it "
    "recommends Unlaunch.",
    "New colours: DS Medic now takes the favourite colour chosen in the console's own settings, like the DSi "
    "Menu. Settings > Colours picks another (Pink is still there). The icon is blue now.",
    "Install Tools: gets tools and replacement files (nds-bootstrap, TWiLight Menu++, the Unlaunch installer...) "
    "from your DS Medic server, each checked against its SHA-1 first. Anything that changes the NAND shows a "
    "strong warning before it is put on the card.",
    "Repair Mode can download new copies of missing or damaged files, move macOS junk files out of the way, and "
    "\"Search online\" shows a QR code that looks a problem up on your phone.",
    "Battery Health Test in the main menu: a guided 2 minute test of the charge at rest, under load and after a "
    "rest, with a clear health verdict.",
    "More Tests: clock accuracy, an automatic speaker and microphone test, a burn-in test and a hinge cable test.",
    "Motherboard revision and a more exact model (DSi or DSi XL, and which board revision) in System Info.",
    "A clock and a battery icon at the top of every screen, a simple view of the results (Y), and Show IDs in "
    "System Info to unmask serial numbers until DS Medic is closed.",
    "Check for Updates: asks your DS Medic server for a newer version, shows what changed, and checks the "
    "download before it replaces this copy (the old one is kept as .bak).",
    "Send Feedback: report a problem, an idea or what you like, typed on an on-screen keyboard. It goes to your "
    "DS Medic server, or a QR code opens it as a GitHub issue on your phone. No names or serial numbers.",
    "Fixed: Clock accuracy could warn about a good clock (the measurement itself was too coarse).",
    "This changelog, and a short \"What's new\" after each update.",
    NULL,
};

static const char *const k_v110[] = {
    "Repair Mode: lists every problem as FIX (DS Medic can repair it) or TIP (advice), and shows what it will "
    "change before anything is written.",
    "SD card repairs: FAT copies that differ, the \"not safely removed\" flag, the FSInfo sector, the backup boot "
    "sector and lost clusters.",
    "NAND repairs (DSi mode, with a NAND backup): FAT copies and blank TWLCFG files. Firmware: a damaged "
    "settings copy. Clock: a date and time editor.",
    "Undo journal: every write is checked, and a failed repair (or a power cut) puts everything back.",
    "Stuck Pixel Fixer, and a NAND backup tool.",
    NULL,
};

static const char *const k_v100[] = {
    "First release: health checks for NAND, firmware, SD card, card speed, battery, clock, memory, touch screen, "
    "buttons, screens, sound, cameras, Wi-Fi and the internet.",
    "Full System Info with every detail DS Medic can read, and a report file on the card.",
    "Two editions: TWiLight Menu++ and the DSpico flashcart, with a Basic Health Check on a DS or DS Lite.",
    NULL,
};

static const cl_version k_versions[] = {
    { "1.3.3", "December 2026", k_v133 },
    { "1.3.2", "December 2026", k_v132 },
    { "1.3.1", "December 2026", k_v131 },
    { "1.3.0", "December 2026", k_v130 },
    { "1.2.0", "December 2026", k_v120 },
    { "1.1.0", "December 2026", k_v110 },
    { "1.0.0", "December 2026", k_v100 },
};

void changelog_screen(void)
{
    dm_section s;
    sec_init(&s, "changelog", "What's New / Changelog", 0);
    sec_unscored(&s);
    for (size_t v = 0; v < DM_ARRAY_LEN(k_versions); v++)
    {
        const cl_version *cv = &k_versions[v];
        sec_head(&s, "Version %s%s (%s)", cv->version, strcmp(cv->version, DM_VERSION_STR) ? "" : ", this one",
                 cv->when);
        for (int i = 0; cv->items[i]; i++)
            sec_add(&s, ST_INFO, LN_TEXT, "%s", cv->items[i]);
    }
    sec_finish(&s);
    dm_strlcpy(s.summary, "What changed in each version", sizeof(s.summary));
    view_section(&s, NULL);
    sec_free(&s);
}

// DS Medic was used before this start (an older version leaves its folder).
static bool used_before(void)
{
    static const char *const k_files[] = { "DSMedic_Report.txt", "repair_log.txt", "nand_backup.bin",
                                           "firmware_backup.bin" };
    char path[DM_PATH_MAX];
    for (size_t i = 0; i < DM_ARRAY_LEN(k_files); i++)
    {
        if (!repair_path(k_files[i], path, sizeof(path)))
            continue;
        FILE *f = fopen(path, "rb");
        if (f)
        {
            fclose(f);
            return true;
        }
    }
    return false;
}

void whats_new_startup(void)
{
    if (!strcmp(A.set.last_version, DM_VERSION_STR))
        return;
    // after an update only: a first start has nothing "new"
    bool updated = A.set.last_version[0] != 0 || used_before();
    const char *from = A.set.last_version[0] ? A.set.last_version : "1.1.0"; // it left no version before 1.2.0
    bool server_new = dm_version_cmp(from, "1.3.0") < 0, count_new = dm_version_cmp(from, "1.3.1") < 0;
    dm_strlcpy(A.set.last_version, DM_VERSION_STR, sizeof(A.set.last_version));
    app_settings_save();
    if (!updated)
        return;
    msg_box("What's new in " DM_VERSION_STR,
            G_BULLET " A new start screen. Every test on its own is behind All Tests.\n" G_BULLET
                     " Fixed: Setup Check took 40 points off when a DSi runs DS Medic from its own SD card.\n\n"
                     "The full list: About > What's New / Changelog.");
    // and what goes online that did not before
    char t[600] = "";
    size_t w = 0;
    if (A.set.unlock == DM_CONSENT_IN)
        w += (size_t)snprintf(t + w, sizeof(t) - w, "%s\n",
                              G_BULLET " While it is online, DS Medic looks for features unlocked for this console. "
                                       "Settings > Unlocked features turns that off.");
    if (server_new)
        w += (size_t)snprintf(t + w, sizeof(t) - w, "%s\n",
                              G_BULLET " DS Medic has its own server now. What you send goes to it encrypted.");
    if (count_new)
        w += (size_t)snprintf(t + w, sizeof(t) - w, "%s\n",
                              G_BULLET " An installed update is counted: only its version and build are sent.");
    if (w)
        msg_box("What goes online", t);
}
