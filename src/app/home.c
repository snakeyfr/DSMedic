// DS Medic - the start screen and the groups behind it: All Tests, Reports
// and About.
// SPDX-License-Identifier: MIT
#include "app.h"

#include <stdio.h>
#include <string.h>

typedef enum
{
    // the start screen
    M_QUICK,
    M_BATTERY,
    M_TESTS,
    M_REPAIR,
    M_TOOLS,
    M_SYSINFO,
    M_REPORTS,
    M_UPDATES,
    M_SETTINGS,
    M_ABOUT,
    M_EXIT,
    // All Tests
    M_NAND,
    M_STORAGE,
    M_SPEED,
    M_FIRMWARE,
    M_POWER,
    M_CLOCK,
    M_MEMORY,
    M_TOUCH,
    M_BUTTONS,
    M_DISPLAY,
    M_AUDIO,
    M_CAMERAS,
    M_WIFI,
    M_NETWORK,
    M_SETUP,
    M_SLOTS,
    M_MORE,
    M_FILES,
    // Reports
    M_REPORT,
    M_DIAG,
    M_SHARE,
    M_FEEDBACK,
    M_HISTORY,
    M_COUNT
} menu_id;

// Short names for the diagnostics report ("after-test:nand").
static const char *const k_keys[M_COUNT] = {
    [M_QUICK] = "quick",     [M_BATTERY] = "battery", [M_REPAIR] = "repair",     [M_TOOLS] = "tools",
    [M_SYSINFO] = "sysinfo", [M_NAND] = "nand",       [M_STORAGE] = "storage",   [M_SPEED] = "speed",
    [M_POWER] = "power",     [M_CLOCK] = "clock",     [M_FIRMWARE] = "firmware", [M_MEMORY] = "memory",
    [M_TOUCH] = "touch",     [M_BUTTONS] = "buttons", [M_DISPLAY] = "display",   [M_AUDIO] = "audio",
    [M_CAMERAS] = "cameras", [M_WIFI] = "wifi",       [M_NETWORK] = "network",   [M_SETUP] = "setup",
    [M_SLOTS] = "slots",     [M_MORE] = "more",       [M_REPORT] = "report",
};

static void tests_menu(void);
static void reports_menu(void);
static void about_menu(void);

// What is behind a tile or a menu line. After it: the "Upload info?" question
// when there are new results, and what the server has unlocked.
static void open_item(menu_id id)
{
    uint32_t gen = A.result_gen;
    switch (id)
    {
    case M_QUICK:
        quick_check();
        break;
    case M_BATTERY:
        battery_health_test();
        break;
    case M_REPAIR:
        repair_mode();
        break;
    case M_TOOLS:
        tools_menu();
        break;
    case M_SYSINFO:
        sysinfo_screen();
        break;
    case M_UPDATES:
        update_check();
        break;
    case M_SETTINGS:
        settings_menu();
        break;
    case M_TESTS: // these ask after each of their own items
        tests_menu();
        return;
    case M_REPORTS:
        reports_menu();
        return;
    case M_ABOUT:
        about_menu();
        return;
    case M_NAND:
        if (run_nand(A.thorough || A.hash_dsiware))
            view_check(SEC_NAND);
        break;
    case M_STORAGE:
        if (run_storage(A.thorough))
            view_check(SEC_STORAGE);
        break;
    case M_SPEED:
        if (run_speed())
            view_check(SEC_SPEED);
        break;
    case M_FIRMWARE:
        run_firmware();
        view_check(SEC_FIRMWARE);
        break;
    case M_POWER:
        power_menu();
        break;
    case M_CLOCK:
        if (run_clock())
            view_check(SEC_CLOCK);
        break;
    case M_MEMORY:
        if (run_memory(true))
            view_check(SEC_MEMORY);
        break;
    case M_TOUCH:
        test_touch_menu();
        break;
    case M_BUTTONS:
        test_buttons();
        break;
    case M_DISPLAY:
        test_display();
        break;
    case M_AUDIO:
        test_audio();
        break;
    case M_CAMERAS:
        test_cameras();
        break;
    case M_WIFI:
        test_wifi_scan();
        break;
    case M_NETWORK:
        test_network();
        break;
    case M_SETUP:
        run_setup();
        view_check(SEC_SETUP);
        break;
    case M_SLOTS:
        run_slots();
        view_check(SEC_SLOTS);
        break;
    case M_MORE:
        more_tests_menu();
        break;
    case M_FILES:
        file_check();
        break;
    case M_REPORT:
        full_report();
        break;
    case M_DIAG:
        diag_menu();
        break;
    case M_SHARE:
        diag_share_qr();
        break;
    case M_FEEDBACK:
        feedback_menu();
        break;
    case M_HISTORY:
        history_screen();
        break;
    default:
        break;
    }
    if (A.result_gen != gen && id != M_DIAG)
        diag_after_test(k_keys[id] ? k_keys[id] : "menu");
    unlock_tell();
}

// ---------------------------------------------------------------------------
// All Tests

static app_tile g_tests[M_COUNT];
static menu_id g_test_ids[M_COUNT];
static int g_ntests;

static app_tile *add_test(menu_id id, ui_icon_id icon, const char *label, const char *name, const char *desc, int sec)
{
    app_tile *t = &g_tests[g_ntests];
    memset(t, 0, sizeof(*t));
    t->label = label;
    t->name = name;
    t->desc = desc;
    t->icon = icon;
    t->sec = sec;
    g_test_ids[g_ntests++] = id;
    return t;
}

// A test this card or this start can't run: shown dimmed, A explains why.
static void add_unavailable(menu_id id, ui_icon_id icon, const char *label, const char *name, const char *why)
{
    add_test(id, icon, label, name,
             "Not possible on this card or in DS mode. Choose it to see why, and which cards can.", -1)
        ->why = why;
}

static void list_tests(void)
{
    // on a DSi in DS mode, the DSi-only tests say why they are missing
    static char why_dsi[320];
    bool dsi_off = !DM_DS_ONLY && A.basic && A.con.dsi_family && !A.con.is_3ds &&
                   app_cannot(DM_NEED_DSI, why_dsi, sizeof(why_dsi));
    g_ntests = 0;
    if (app_dsi())
        add_test(M_NAND, ICO_NAND, "NAND", "NAND Health",
                 "Reads the whole internal NAND (read-only): partitions, file systems, system files, title hashes, "
                 "Unlaunch and bricking risks.",
                 SEC_NAND);
    else if (dsi_off)
        add_unavailable(M_NAND, ICO_NAND, "NAND", "NAND Health", why_dsi);
    add_test(M_STORAGE, ICO_SD, app_on_dsi_sd() ? "SD Card" : "Storage",
             app_on_dsi_sd() ? "SD Card" : "Flashcart Storage",
             "Partition table, file system health, cluster size, free space, both FATs, fragmentation risks and the "
             "card's identity.",
             SEC_STORAGE);
    add_test(M_SPEED, ICO_SPEED, "Speed", "Storage Speed Test",
             "Writes, verifies and reads a temporary file to measure real read/write speed. The file is deleted "
             "afterwards.",
             SEC_SPEED);
    add_test(M_FIRMWARE, ICO_CHIP, "Firmware", "Firmware & Settings",
             "Checks the firmware header, user settings copies, Wi-Fi calibration, touch calibration, CRCs and "
             "the flash chip.",
             SEC_FIRMWARE);
    add_test(M_POWER, ICO_POWER, "Power", "Battery & Power",
             "Battery level and charger, power chip registers, temperature, the power LED, and a runtime test "
             "that estimates battery health.",
             SEC_POWER);
    add_test(M_CLOCK, ICO_CLOCK, "Clock", "Clock (RTC)",
             "Checks that the real-time clock ticks correctly, keeps a valid date and has not lost power.", SEC_CLOCK);
    add_test(M_MEMORY, ICO_MEMORY, "Memory", "Memory Test",
             "Full test of the free main RAM and the spare video RAM banks with several patterns.", SEC_MEMORY);
    add_test(M_TOUCH, ICO_TOUCH, "Touch", "Touch Screen",
             "Digitizer tests: accuracy, steadiness, straight lines, dead spots, pressure and a live raw view.",
             SEC_TOUCH);
    add_test(M_BUTTONS, ICO_BUTTONS, "Buttons", "Buttons & Hinge",
             "Every button and the lid switch, sampled at high speed to catch worn, bouncing switches.", SEC_INPUT);
    add_test(M_DISPLAY, ICO_DISPLAY, "Display", "Display",
             "Test patterns for dead pixels, colour faults and flicker, plus a backlight test.", SEC_DISPLAY);
    add_test(M_AUDIO, ICO_AUDIO, "Audio", "Audio",
             "Left/right speaker tones, a frequency sweep and a microphone test.", SEC_AUDIO);
    if (app_dsi())
        add_test(M_CAMERAS, ICO_CAMERA, "Cameras", "Cameras",
                 "Live preview of the inner and outer cameras with frame rate and image checks.", SEC_CAMERA);
    else if (dsi_off)
        add_unavailable(M_CAMERAS, ICO_CAMERA, "Cameras", "Cameras", why_dsi);
    add_test(M_WIFI, ICO_WIFI, "Wi-Fi", "Wi-Fi Scan",
             "Lists nearby networks with signal, channel and security, and finds the best channel.", SEC_WIFI);
    add_test(M_NETWORK, ICO_NETWORK, "Network", "Network Test",
             "Connects with your saved settings and tests the router, DNS, internet servers, web access and "
             "download speed.",
             SEC_NETWORK);
#if defined(DM_EDITION_DSPICO)
    add_test(M_SETUP, ICO_SETUP, "DSpico", "Setup Check: your DSpico",
             "Checks your DSpico: its driver, the Pico Launcher and Pico Loader files, and what works with it.",
#elif defined(DM_EDITION_FLASHCART)
    add_test(M_SETUP, ICO_SETUP, "Flashcart", "Setup Check: your flashcart",
             "Checks your flashcart: which card it is, its driver, its menu's files and what works with it.",
#else
    add_test(M_SETUP, ICO_SETUP, "TWiLight", "Setup Check: TWiLight Menu++",
             "Checks the TWiLight Menu++ setup: _nds folder, settings, nds-bootstrap, Unlaunch and common mistakes.",
#endif
             SEC_SETUP);
    add_test(M_SLOTS, ICO_SLOTS, "Slots", "Slot-1 / Slot-2",
             "Game card slot power state, the DLDI driver and any GBA cartridge.", SEC_SLOTS);
    add_test(M_MORE, ICO_MORE, "More", "More Tests",
             "Clock accuracy, an automatic speaker and microphone test, a stability (burn-in) test and a hinge "
             "cable test.",
             SEC_EXTRA);
    if (unlocked(DM_FEAT_FILES))
        add_test(M_FILES, ICO_FILE, "Files", "File Check",
                 "Size and checksums of any file on the card, to compare it with the one of a download. Finds .nds "
                 "files that were cut off.",
                 -1)
            ->beta = true;
}

static void tests_top(int i)
{
    const app_tile *t = &g_tests[i];
    top_describe(t->name, t->desc, t->sec);
}

static void tests_menu(void)
{
    static int sel;
    for (;;)
    {
        list_tests();
        int c = tiles_pick("All Tests", g_tests, g_ntests, 3, false, &sel, tests_top, NULL);
        if (c < 0)
            return;
        open_item(g_test_ids[c]);
    }
}

// ---------------------------------------------------------------------------
// Reports, About

static void reports_menu(void)
{
    static int sel;
    for (;;)
    {
        bool history = unlocked(DM_FEAT_HISTORY);
        const menu_item items[] = {
            { "Generate Full Report",
              "Runs every automatic check and saves DSMedic_Report.txt on the card, ready to share for help.", -1,
              false, NULL },
            { "Send Device Diagnostics Info",
              "Sends your test results and basic console info to help improve DS Medic, over your saved Wi-Fi. "
              "Nothing personal is sent, and it is never shared. You can read the data first.",
              -1, false, NULL },
            { "Share with a phone",
              "A short summary of the results as a QR code: your phone's camera reads it from the screen, with no "
              "Wi-Fi needed.",
              -1, false, NULL },
            { "Send Feedback",
              "Tell us about a problem, an idea or what you like. Type it on the touch screen and read it before "
              "it goes: to the DS Medic server, or with a QR code as a GitHub issue from your phone.",
              -1, false, NULL },
            { "Health History (beta)",
              "The health score of every check, as a graph: see whether your console, its battery or its card gets "
              "worse over time. It stays on your card.",
              -1, false, NULL },
        };
        static const menu_id k_ids[] = { M_REPORT, M_DIAG, M_SHARE, M_FEEDBACK, M_HISTORY };
        int c = menu_pick("Reports", items, (int)DM_ARRAY_LEN(items) - !history, &sel, NULL);
        if (c < 0)
            return;
        open_item(k_ids[c]);
    }
}

static void about(void)
{
    dm_section s;
    sec_init(&s, "about", "About DS Medic", 0);
    sec_unscored(&s);
    sec_head(&s, "DS Medic " DM_VERSION_STR ", " DM_EDITION_NAME);
    sec_add(&s, ST_NONE, LN_TEXT, "A health checker and repair tool for the DS, DS Lite, DSi and DSi XL, inspired by "
                                  "WiiMedic. Free and open source.");
    sec_add(&s, ST_NONE, LN_TEXT,
#if defined(DM_EDITION_DSPICO)
            "This build is for a DSpico: every check on a DSi in DSi mode, the Basic Health Check in DS mode, and the "
            "Pico Launcher files on the card.");
#elif defined(DM_EDITION_FLASHCART)
            "This build is for flashcarts: it checks what a DS and a DS Lite have, on a DSi too, and which card you "
            "use. It is without the parts for a DSi's NAND and cameras, which leaves more memory free.");
#else
            "This build is for a console's own SD card, started from TWiLight Menu++ or Unlaunch: every check, with "
            "the NAND, the cameras and the TWiLight Menu++ files.");
#endif
    sec_head(&s, "Made with the help of AI, and made well");
    sec_add(&s, ST_NONE, LN_TEXT, "Some of DS Medic was made with Claude, an AI assistant. It is really well made: "
                                  "more than " DM_CHECKS_TEXT " automatic checks run before a version comes out, on "
                                  "pretend consoles with healthy and broken parts.");
    sec_head(&s, "How it keeps your console safe");
    sec_add(&s, ST_NONE, LN_TEXT, "The checks only read. Repair Mode explains and asks before every change, keeps "
                                  "undo data, checks its work and undoes a repair that fails. Use it at your own "
                                  "risk.");
    sec_head(&s, "Where its files are");
    sec_add(&s, ST_NONE, LN_TEXT, "In the DSMedic folder on your card: settings, reports, logs and backups. Test "
                                  "results are not kept: every start of DS Medic begins from nothing, and every check "
                                  "looks again.");
    sec_head(&s, "Your privacy");
    sec_add(&s, ST_NONE, LN_TEXT, "Reports go out only when you say so, encrypted, and are never shared or used against "
                                  "you. Settings has a switch for everything that goes online.");
    sec_head(&s, "Thanks to");
    sec_add(&s, ST_NONE, LN_TEXT, "%s with libnds and DSWiFi, the X11 misc-fixed fonts, and the people who documented "
                                  "these consoles.",
            DM_SDK_VERSION);
    sec_finish(&s);
    view_section(&s, NULL);
    sec_free(&s);
}

static void page_qr(const char *title, const char *url, const char *what)
{
    char t[300];
    const char *shown = strstr(url, "://");
    snprintf(t, sizeof(t), "Point your phone's camera at the top screen to open %s", what);
    qr_screen(title, url, t, shown ? shown + 3 : url);
}

static void about_menu(void)
{
    static int sel;
    for (;;)
    {
        app_server_info s;
        char why[200], site[80] = "";
        // the server built into this copy has the website too
        if (app_server(&s, why, sizeof(why)) && !s.own)
            snprintf(site, sizeof(site), "https://%s", s.host);
        const menu_item items[] = {
            { "About DS Medic", "Version, how it was made, how it keeps your console safe, and thanks.", -1, false,
              NULL },
            { "What's New / Changelog", "What changed in each version of DS Medic.", -1, false, NULL },
            { "Website on your phone",
              "A QR code that opens the DS Medic website: news, downloads, answers and what happens to your data.", -1,
              !site[0], "This copy of DS Medic was built without a server, so it does not know the website." },
            { "GitHub page on your phone",
              "A QR code that opens the project's page: every version, the source code and a place to report problems.",
              -1, false, NULL },
        };
        switch (menu_pick("About", items, (int)DM_ARRAY_LEN(items), &sel, NULL))
        {
        case 0:
            about();
            break;
        case 1:
            changelog_screen();
            break;
        case 2:
            page_qr("Website", site, "the DS Medic website: news, downloads, answers and what happens to your data.");
            break;
        case 3:
            page_qr("GitHub page", DM_PROJECT_URL,
                    "DS Medic's page on GitHub: every version, the source code and a place to report problems.");
            break;
        default:
            return;
        }
    }
}

// ---------------------------------------------------------------------------
// the start screen

static const app_tile k_home[] = {
    { "Quick Health Check", NULL, "Checks the whole console in about a minute and gives it a health score.",
      "Start here: about a minute", ICO_HEART, -1, false, NULL },
    { "Battery Test", "Battery Health Test", "A guided 2 minute test: at rest, under load, and a clear verdict.", NULL,
      ICO_BATTERY, SEC_POWER, false, NULL },
    { "All Tests", NULL, "Each test on its own: NAND, card, screens, buttons, sound and more.", NULL,
      ICO_TESTS, -1, false, NULL },
    { "Repair Mode", NULL, "Fixes what the checks find. It explains and asks before every change.", NULL, ICO_WRENCH,
      -1, false, NULL },
    { "Install Tools", NULL, "Tools and replacement files from the DS Medic server, each checked first.", NULL,
      ICO_DOWNLOAD, -1, false, NULL },
    { "System Info", NULL, "Every detail that DS Medic can read about your console.", NULL, ICO_CONSOLE, -1, false,
      NULL },
    { "Reports", NULL, "Save a full report, send results or feedback, or share them with a phone.", NULL, ICO_REPORT,
      -1, false, NULL },
    { "Updates", "Check for Updates", "Looks for a newer DS Medic. Nothing is installed until you say so.", NULL,
      ICO_UPDATE, -1, false, NULL },
    { "Settings", NULL, "Privacy, diagnostics, unlocked features, colours and how checks work.", NULL, ICO_GEAR, -1,
      false, NULL },
    { "About", NULL, "How DS Medic was made, what is new, and its pages for your phone.", NULL, ICO_ABOUT, -1, false,
      NULL },
    { "Exit", NULL, "Back to the loader.", NULL, ICO_EXIT, -1, false, NULL },
};
static const menu_id k_home_ids[] = { M_QUICK,   M_BATTERY,  M_TESTS,   M_REPAIR,   M_TOOLS, M_SYSINFO,
                                      M_REPORTS, M_UPDATES, M_SETTINGS, M_ABOUT, M_EXIT };
static app_tile g_home[DM_ARRAY_LEN(k_home)];

// The parts of the console, each in the colour of its last result. Returns
// how many of them were checked, *all: of how many.
static int draw_parts(int y, int *all)
{
    static const struct
    {
        uint8_t icon, sec;
        bool dsi; // only in DSi mode
    } k_parts[] = {
        { ICO_NAND, SEC_NAND, true },        { ICO_SD, SEC_STORAGE, false },   { ICO_CHIP, SEC_FIRMWARE, false },
        { ICO_BATTERY, SEC_POWER, false },   { ICO_CLOCK, SEC_CLOCK, false },  { ICO_MEMORY, SEC_MEMORY, false },
        { ICO_TOUCH, SEC_TOUCH, false },     { ICO_BUTTONS, SEC_INPUT, false }, { ICO_DISPLAY, SEC_DISPLAY, false },
        { ICO_AUDIO, SEC_AUDIO, false },     { ICO_CAMERA, SEC_CAMERA, true }, { ICO_WIFI, SEC_WIFI, false },
    };
    int n = 0, checked = 0, pitch = 20;
    for (unsigned i = 0; i < DM_ARRAY_LEN(k_parts); i++)
        n += !(k_parts[i].dsi && A.basic);
    int x = (SCR_W - n * pitch + pitch - UI_ICON) / 2;
    for (unsigned i = 0; i < DM_ARRAY_LEN(k_parts); i++)
    {
        if (k_parts[i].dsi && A.basic)
            continue;
        const dm_section *s = &A.sec[k_parts[i].sec];
        ui_icon(SCR_TOP, k_parts[i].icon, x, y, s->ran ? ui_status_color(s->status) : C_DIMMER, C_BG);
        checked += s->ran;
        x += pitch;
    }
    *all = n;
    return checked;
}

static void home_top(int idx)
{
    const app_tile *t = &g_home[idx];
    top_header();
    top_identity(57);
    int fails = 0, overall = app_overall(&fails), all, checked = draw_parts(124, &all);
    ui_round_rect(SCR_TOP, 6, 84, SCR_W - 12, 36, C_PANEL);
    if (overall >= 0)
    {
        uint16_t col = ui_score_color(overall);
        char b[24];
        snprintf(b, sizeof(b), "%d", overall);
        int x = ui_text(SCR_TOP, &font_big, 16, 92, col, b);
        ui_text(SCR_TOP, &font_small, x + 2, 100, C_DIM, "/100");
        ui_text(SCR_TOP, &font_bold, 88, 88, col, dm_verdict(overall));
        snprintf(b, sizeof(b), "%d of %d checked", checked, all);
        ui_text_right(SCR_TOP, &font_small, 240, 90, C_DIM, b);
        ui_bar(SCR_TOP, 88, 104, 152, 8, overall, col, C_PANEL2);
    }
    else
    {
        ui_text_center(SCR_TOP, &font_bold, SCR_W / 2, 88, C_TEXT, "No health score yet");
        ui_text_center(SCR_TOP, &font_small, SCR_W / 2, 104, C_DIM,
                       A.basic ? "Tap Basic Health Check to get one" : "Tap Quick Health Check to get one");
    }
    ui_round_rect(SCR_TOP, 6, 145, SCR_W - 12, 43, C_PANEL);
    ui_text(SCR_TOP, &font_bold, 14, 148, C_ACC_L, t->name ? t->name : t->label);
    char lines[2][64];
    int n = ui_wrap(t->desc, 39, lines, 2);
    for (int i = 0; i < n; i++)
        ui_text(SCR_TOP, &font_small, 14, 163 + i * 11, C_TEXT, lines[i]);
}

static const menu_footer k_diag_button = { "SELECT: Send device diagnostics info?", K_SELECT };

void home_menu(void)
{
    int sel = 0;
    memcpy(g_home, k_home, sizeof(g_home));
    if (A.basic)
    {
        g_home[0].label = "Basic Health Check";
        g_home[0].desc = "Checks this console in under a minute and gives it a health score.";
        g_home[0].note = "Start here: under a minute";
    }
    unlock_tell();
    for (;;)
    {
        int c = tiles_pick("DS Medic", g_home, (int)DM_ARRAY_LEN(g_home), 2, true, &sel, home_top, &k_diag_button);
        if (c == MENU_FOOTER)
            open_item(M_DIAG);
        else if (c < 0)
            continue; // B does nothing here
        else if (k_home_ids[c] != M_EXIT)
        {
            open_item(k_home_ids[c]);
            if (A.leave)
                return;
        }
        else if (ask_yes_no("Exit", "Leave DS Medic and return to the loader?", "Exit", "Stay"))
            return;
    }
}
