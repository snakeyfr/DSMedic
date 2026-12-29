// DS Medic - "What's new" after an update, and the changelog.
// SPDX-License-Identifier: MIT
#include "app.h"
#include "lang.h"
#include "update.h"

#include <stdio.h>
#include <string.h>

typedef struct
{
    const char *version;
    const char *when;
    const char *const *items;
} cl_version;

static const char *const k_v200[] = {
    "A completely new look: five tabs for the checks, the tests, the repairs, the information and the rest, and a picture "
    "of your console that shows what a result is about.",
    "New default colours, Ocean. The green ones are still there: Settings > Colours > Mint.",
    "Chip Test: gives the parts of the main chip sums and pictures whose results are known, and compares. Maths unit, "
    "timers, interrupts, memory copying, 3D graphics.",
    "Memory Test: also the video memory and the small fast memories, cells that disturb each other, and whether the "
    "memory keeps what it holds.",
    "Stress Test: runs the checks in turn for 10 minutes, an hour or until you stop it, and counts every error.",
    "Screen Lab: test pictures as monitor testers use them, for black and white level, sharpness, flicker and motion.",
    "Sound Lab: what the microphone hears as a live picture, a tone generator, and the range of both speakers.",
    "Live Monitor: battery, charger, clock, memory, microphone, buttons and touch at a glance, as they change.",
    "Wi-Fi Scan says how many networks are on the channels 1, 6 and 11, and which of the three has the least company.",
    "The report is also saved as a web page, DSMedic_Report.html, which is easier to read on a phone or a PC.",
    "Would you like to try new things first? Settings > Ask to be a tester sends your request, and the answer comes as a "
    "message.",
    "When DS Medic is online and there is a newer version, it asks whether you want it: Yes, No or Don't ask again.",
    "Fewer questions: \"Upload info?\" comes once each time you start DS Medic, and no longer after every test.",
    "Thorough checks stay on once you turn them on. After an update DS Medic asks if you want them.",
    "The QR code for a GitHub issue has your DS Medic ID in it, so that reports from your console can be found.",
    "This is a beta: it has run on simulated consoles and in an emulator, and not on a real console yet.",
    NULL,
};

static const char *const k_v150[] = {
    "NAND Health reads every block of the DSi's NAND, says how many are bad, and names the files they hit. Y shows a map "
    "of all blocks.",
    "One or two bad blocks are normal: with two, the health of the blocks is 98%. From three on there is a small "
    "warning.",
    "The chip of a DSi replaces worn blocks by itself, and does not say how many. So DS Medic counts the blocks that "
    "cannot be read any more.",
    "Make a NAND backup goes on when a part of the NAND cannot be read. It saves everything else and says how much is "
    "missing. It used to stop there.",
    "Fixed: NAND Health said \"Damaged: /sys/cert.sys\" on DSi consoles that work well. It looks at every certificate in "
    "this file now, and at which ones the DSi's own menu needs.",
    "Checks with a progress screen take less time, because the screen is drawn less often.",
    "The DS Medic server signs what it unlocks now, for one console only. Writing it into a file on the card does nothing "
    "any more. Testers go online once after this update, with Settings > Unlocked features > Check now.",
    "People post the QR code with the summary, so it has no serial number any more, unless you chose Show IDs.",
    "Health History, an unlocked feature, keeps the number of bad blocks, so you see if it grows.",
    "Fixed: when 99 reports were on the card, the next one replaced the last of them.",
    "Fixed: when a part of a photo could not be read, Save your photos left out the whole photo. Now it saves what comes "
    "before that part.",
    NULL,
};

static const char *const k_v141[] = {
    "New icons: green for the TWiLight Menu++ build, like DS Medic itself, and pink for the DSpico build.",
    "If the DS Medic server has blocked this console, DS Medic says so. The checks and repairs work as before.",
    "Fixed: in French, German, Italian and Spanish, Updates said \"=Main\" and \"=Beta\" instead of Main and Beta.",
    "Fixed: with too little memory left, DS Medic could crash, and a check could look better than it was.",
    "Fixed: a power failure right before an EXPERIMENTAL NAND repair could cost TWiLight Menu++'s settings.",
    NULL,
};

static const char *const k_v140[] = {
    "A new start screen with seven big buttons. Every test on its own is behind All Tests, and everything to save, "
    "send or share is behind Reports.",
    "A developer who read the code told us that parts of it were guesses. Those are gone: the scores out of 100, the "
    "2-minute battery test with its verdict, and some touch and stress tests.",
    "Battery Test: charge the battery, let the console run until it switches off, and compare the hours with "
    "Nintendo's for a new battery. There is no quick way: the console only reports a few steps.",
    "Results are in plain words: what is fine, what is not, and what you can do about it. SOURCES.md on GitHub says "
    "where every check comes from and what was not tested.",
    "NAND Health knows Unlaunch and homebrew titles. The newer Unlaunch installer was taken for a damaged System Menu "
    "(\"TMD damaged\"), although nothing was wrong.",
    "The motherboard of a DSi is read from its main chip now. The Wi-Fi card was used before, and that named some "
    "boards wrongly. System Info also shows the day of the final factory test.",
    "Repairs that write to the NAND, to the card's file system or to the firmware chip are off until you turn on "
    "Settings > Experimental tools. As of December 23, 2026 they have not been tested on a real console.",
    "Repairs of the NAND also need a battery of 70% or more, or the charger, and a NAND backup that was checked. The "
    "POWER button waits until a repair is finished.",
    "Repair Mode starts with your problems and asks one clear question before it changes something. Its tips were "
    "checked against Nintendo's own help pages and other public guides.",
    "DS Medic speaks French, German, Italian and Spanish. It follows the language of your console, or the one you "
    "choose in Settings.",
    "Three builds: TWiLight Menu++, DSpico and Flashcart. The DSpico has its own, with everything that a DSi can do "
    "in DSi mode, and in DS mode it works as before. The Flashcart build is only for DS mode.",
    "New in Repair Mode: Save your photos copies the photos of a DSi to the card, and Check a NAND backup says if a "
    "backup is complete and from this console.",
    "New: the fake card test finds memory cards that hold less than they say.",
    "Updates have branches: Main has the finished versions, and Beta has the next one earlier. You can choose either "
    "at any time in More > Updates. Testers have a branch of their own.",
    "New: some tools go to testers first, like the Signal Meter for Wi-Fi, the Read Test and Card Space for the memory "
    "card. Settings > Unlocked features says how to become a tester, and can turn all of that off.",
    "A light look in mint green. The old colours are in Settings > Colours.",
    "On a DSpico, Setup Check knows other menus than Pico Launcher, too, and says when their files are hidden. A file "
    "that it does not find there is only a note now: the card did start.",
    "Fixed: on a DSi that runs DS Medic from its own SD card, Setup Check took 40 points off. It took DS Medic's own "
    "empty card driver for the one of a flashcart.",
    "Fixed: Run again did nothing in the results of a health check.",
    "Fixed: the live picture of the camera test could stand still, and the Power LED test did not work on a DSi.",
    "Fixed: a battery that is charging in a DSi was shown as full. A DSi only knows its level without the charger.",
    "Fixed: many small things, from texts that were cut off to private details that a report could show in rare cases.",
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
    { "2.0.0", "December 2026", k_v200 },
    { "1.5.0", "December 2026", k_v150 },
    { "1.4.1", "December 2026", k_v141 },
    { "1.4.0", "December 2026", k_v140 },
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
    sec_init(&s, "changelog", "What's New / Changelog");
    s.about = "What changed in each version of DS Medic.";
    for (size_t v = 0; v < DM_ARRAY_LEN(k_versions); v++)
    {
        const cl_version *cv = &k_versions[v];
        sec_head(&s, "Version %s%s (%s)", cv->version, strcmp(cv->version, DM_VERSION_STR) ? "" : ", this one",
                 cv->when);
        for (int i = 0; cv->items[i]; i++)
            sec_add(&s, ST_INFO, LN_TEXT, "%s", cv->items[i]);
    }
    sec_finish(&s);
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

// What is new for whoever had an older version than this one. The full list is in the changelog above.
static const struct
{
    const char *version, *news;
} k_news[] = {
    { "2.0.0", G_BULLET " A completely new look. The green colours are in Settings > Colours." },
    { "2.0.0", G_BULLET " New: Chip Test, Stress Test, Screen Lab, Sound Lab and Live Monitor." },
    { "2.0.0", G_BULLET " The report is saved as a web page too." },
    { "2.0.0", G_BULLET " Settings > Ask to be a tester." },
    { "1.5.0", G_BULLET " NAND Health counts bad blocks." },
};

static void tell_news(const char *from)
{
    char title[40], t[700] = "";
    phrase(title, sizeof(title), "What's new in %s", DM_VERSION_STR);
    for (size_t i = 0; i < DM_ARRAY_LEN(k_news); i++)
        if (dm_version_cmp(from, k_news[i].version) < 0)
            phrase_add(t, sizeof(t), "%s\n", k_news[i].news);
    phrase_add(t, sizeof(t), "%s", "\nThe full list is in More > About.");
    msg_box(title, t);
}

// DS Medic 1.4 kept what was unlocked in the settings file, where anybody could write it.
static void tell_testers(void)
{
    if (A.set.had_unlocked)
        msg_box("Unlocked features", "What is unlocked for this console is signed by the DS Medic server now, so that "
                                     "nobody can make it up.\n\nTo get your features back, go online once:\n"
                                     "Settings > Unlocked features > Check now.");
}

// What goes online that did not in the version from.
static void tell_online(const char *from)
{
    char t[600] = "";
    if (dm_version_cmp(from, "1.4.0") < 0 && A.set.unlock == DM_CONSENT_IN)
        phrase_add(t, sizeof(t), "%s\n",
                   G_BULLET " While it is online, DS Medic looks for features unlocked for this console. "
                            "Settings > Unlocked features turns that off.");
    if (dm_version_cmp(from, "1.3.0") < 0)
        phrase_add(t, sizeof(t), "%s\n",
                   G_BULLET " DS Medic has its own server now. What you send goes to it encrypted.");
    if (dm_version_cmp(from, "1.3.1") < 0)
        phrase_add(t, sizeof(t), "%s\n",
                   G_BULLET " An installed update is counted: only its version and build are sent.");
    if (t[0])
        msg_box("What goes online", t);
}

// Whether the checks may take longer and look closer.
static void ask_thorough(void)
{
    if (A.set.thorough || !A.set.ask_thorough)
        return;
    const int c = ask_choice3("Thorough checks",
                              app_dsi() ? "Would you like to turn on Thorough checks?\n\nThe NAND and card checks then "
                                          "also walk through every folder, follow every file and verify every installed "
                                          "title. That finds more and takes a few minutes longer.\n\nSettings can change "
                                          "it at any time."
                                        : "Would you like to turn on Thorough checks?\n\nThe card check then also walks "
                                          "through every folder and follows every file. That finds more and takes longer, "
                                          "a few minutes on a full card.\n\nSettings can change it at any time.",
                              "Turn on", "Don't ask again", "Not now");
    if (c < 0)
        return;
    A.set.thorough = c == 0;
    A.set.ask_thorough = false;
    app_settings_save();
}

void whats_new_startup(void)
{
    if (!strcmp(A.set.last_version, DM_VERSION_FULL))
        return;
    // after an update only: a first start has nothing "new"
    bool updated = A.set.last_version[0] != 0 || used_before();
    char from[sizeof(A.set.last_version)];
    dm_strlcpy(from, A.set.last_version[0] ? A.set.last_version : "1.1.0", sizeof(from)); // it left none before 1.2.0
    dm_strlcpy(A.set.last_version, DM_VERSION_FULL, sizeof(A.set.last_version));
    app_settings_save();
    if (!updated)
        return;
    tell_news(from);
    tell_online(from);
    tell_testers();
    ask_thorough();
}
