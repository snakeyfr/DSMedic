// DS Medic - entry point, splash screen, main menu, settings.
// SPDX-License-Identifier: MIT
#include "app.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// ---------------------------------------------------------------------------
// splash

static void splash_draw(const char *status, int beat)
{
    ui_clear(SCR_TOP, C_BG);
    ui_gradient_v(SCR_TOP, 0, 0, SCR_W, SCR_H, C_HEADER, C_BG);
    ui_image_draw(SCR_TOP, &img_badge_big, (SCR_W - img_badge_big.w) / 2, 26);
    ui_image_draw(SCR_TOP, &img_logo, (SCR_W - img_logo.w) / 2, 92);
    ui_text_center(SCR_TOP, &font_small, SCR_W / 2, 146, C_DIM, DM_EDITION_NAME);
    ui_text_center(SCR_TOP, &font_small, SCR_W / 2, 160, C_DIMMER, "Version " DM_VERSION_STR);

    ui_clear(SCR_BOT, C_BG);
    // heartbeat line
    int y0 = 80;
    ui_hline(SCR_BOT, 20, y0, 216, C_ACC_D);
    static const int8_t wave[] = { 0, 0, -3, 4, -18, 22, -8, 0, 3, 0 };
    int x = 20 + (beat * 4) % 176;
    for (unsigned i = 1; i < sizeof(wave); i++)
        ui_line(SCR_BOT, x + (int)(i - 1) * 4, y0 + wave[i - 1], x + (int)i * 4, y0 + wave[i], C_ACC);
    ui_text_center(SCR_BOT, &font_bold, SCR_W / 2, 112, C_TEXT, status);
    ui_text_center(SCR_BOT, &font_small, SCR_W / 2, 170, C_DIMMER, "Checks only read " G_BULLET " repairs ask first");
}

// ---------------------------------------------------------------------------
// main menu

typedef enum
{
    M_QUICK,
    M_REPAIR,
    M_TOOLS,
    M_BATTERY,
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
    M_SYSINFO,
    M_REPORT,
    M_DIAG,
    M_FEEDBACK,
    M_SETTINGS,
    M_ABOUT,
    M_CHANGELOG,
    M_UPDATES,
    M_EXIT,
    M_COUNT
} menu_id;

static menu_item g_items[M_COUNT];
static int g_ids[M_COUNT];
static int g_nitems;

static void add_item(menu_id id, const char *label, const char *desc, int sec)
{
    menu_item *it = &g_items[g_nitems];
    it->label = label;
    it->desc = desc;
    it->sec = sec;
    it->disabled = false;
    it->why = NULL;
    g_ids[g_nitems++] = id;
}

// A test this card or this start can't run: listed dimmed, A explains why.
static void add_unavailable(menu_id id, const char *label, const char *why)
{
    add_item(id, label, "Not possible on this card or in DS mode. Press A to see why, and which cards can.", -1);
    g_items[g_nitems - 1].disabled = true;
    g_items[g_nitems - 1].why = why;
}

static void build_menu(void)
{
    // on a DSi in DS mode, the DSi-only tests say why they are missing
    static char why_dsi[320];
    bool dsi_off = A.basic && A.con.dsi_family && !A.con.is_3ds && app_cannot(DM_NEED_DSI, why_dsi, sizeof(why_dsi));
    g_nitems = 0;
    if (A.basic)
        add_item(M_QUICK, "Basic Health Check",
                 "A stripped-down check for DS-mode consoles: firmware, battery, clock, memory, storage, setup and "
                 "slots. Takes under a minute.",
                 -1);
    else
        add_item(M_QUICK, "Quick Health Check",
                 "Checks firmware, battery, clock, memory, the SD card and the NAND in about a minute, then shows "
                 "an overall health score.",
                 -1);
    add_item(M_REPAIR, "Repair Mode",
             "Fixes problems the checks find: file system errors on the card and the NAND, a damaged settings copy, "
             "the clock and stuck pixels. Explains and asks before every change.",
             -1);
    add_item(M_TOOLS, "Install Tools",
             "Gets tools and replacement files (nds-bootstrap, TWiLight Menu++, the Unlaunch installer...) from "
             "your DS Medic server. Each file is checked first.",
             -1);
    add_item(M_BATTERY, "Battery Health Test",
             "A guided battery check in about 2 minutes: the charge at rest, under load and after a rest, whether "
             "the charger is seen, and a health verdict.",
             SEC_POWER);
    if (!A.basic)
        add_item(M_NAND, "NAND Health",
                 "Reads the whole internal NAND (read-only): partitions, file systems, system files, title hashes, "
                 "Unlaunch and bricking risks.",
                 SEC_NAND);
    else if (dsi_off)
        add_unavailable(M_NAND, "NAND Health", why_dsi);
    add_item(M_STORAGE, app_on_dsi_sd() ? "SD Card" : "Flashcart Storage",
             "Partition table, file system health, cluster size, free space, both FATs, fragmentation risks and the "
             "card's identity.",
             SEC_STORAGE);
    add_item(M_SPEED, "Storage Speed Test",
             "Writes, verifies and reads a temporary file to measure real read/write speed. The file is deleted "
             "afterwards.",
             SEC_SPEED);
    add_item(M_FIRMWARE, "Firmware & Settings",
             "Checks the firmware header, user settings copies, Wi-Fi calibration, touch calibration, CRCs and "
             "the flash chip.",
             SEC_FIRMWARE);
    add_item(M_POWER, "Battery & Power",
             "Battery level and charger, power chip registers, temperature, the power LED, and a runtime test "
             "that estimates battery health.",
             SEC_POWER);
    add_item(M_CLOCK, "Clock (RTC)",
             "Checks that the real-time clock ticks correctly, keeps a valid date and has not lost power.", SEC_CLOCK);
    add_item(M_MEMORY, "Memory Test",
             "Full test of the free main RAM and the spare video RAM banks with several patterns.", SEC_MEMORY);
    add_item(M_TOUCH, "Touch Screen",
             "Digitizer tests: accuracy, steadiness, straight lines, dead spots, pressure and a live raw view.",
             SEC_TOUCH);
    add_item(M_BUTTONS, "Buttons & Hinge",
             "Every button and the lid switch, sampled at high speed to catch worn, bouncing switches.", SEC_INPUT);
    add_item(M_DISPLAY, "Display", "Test patterns for dead pixels, colour faults and flicker, plus a backlight test.",
             SEC_DISPLAY);
    add_item(M_AUDIO, "Audio", "Left/right speaker tones, a frequency sweep and a microphone test.", SEC_AUDIO);
    if (!A.basic)
        add_item(M_CAMERAS, "Cameras", "Live preview of the inner and outer cameras with frame rate and image checks.",
                 SEC_CAMERA);
    else if (dsi_off)
        add_unavailable(M_CAMERAS, "Cameras", why_dsi);
    add_item(M_WIFI, "Wi-Fi Scan", "Lists nearby networks with signal, channel and security, and finds the best channel.",
             SEC_WIFI);
    add_item(M_NETWORK, "Network Test",
             "Connects with your saved settings and tests the router, DNS, internet servers, web access and "
             "download speed.",
             SEC_NETWORK);
    add_item(M_SETUP, "Setup Check",
#ifdef DM_EDITION_PICO
             "Checks your flashcart: which card it is, its driver, its menu files (Pico Launcher on a DSpico) and "
             "what works with it.",
#else
             "Checks the TWiLight Menu++ setup: _nds folder, settings, nds-bootstrap, Unlaunch and common mistakes.",
#endif
             SEC_SETUP);
    add_item(M_SLOTS, "Slot-1 / Slot-2", "Game card slot power state, the DLDI driver and any GBA cartridge.",
             SEC_SLOTS);
    add_item(M_MORE, "More Tests",
             "Clock accuracy, an automatic speaker and microphone test, a stability (burn-in) test and a hinge "
             "cable test.",
             SEC_EXTRA);
    add_item(M_SYSINFO, "System Info",
             "Every detail DS Medic can read: model, CPU, memory, firmware, Wi-Fi, power, clock, storage, NAND, "
             "registers and software.",
             -1);
    add_item(M_REPORT, "Generate Full Report",
             "Runs every automatic check and saves DSMedic_Report.txt on the card, ready to share for help.", -1);
    add_item(M_DIAG, "Send Device Diagnostics Info",
             "Sends your test results and basic console info to help improve DS Medic, over your saved Wi-Fi. "
             "Nothing personal is sent, and it is never shared. You can read the data first.",
             -1);
    add_item(M_FEEDBACK, "Send Feedback",
             "Tell us about a problem, an idea or what you like. Type it on the touch screen and read it before "
             "it goes: to your DS Medic server, or with a QR code as a GitHub issue from your phone.",
             -1);
    add_item(M_SETTINGS, "Settings", "Privacy mode, diagnostics, colours and NAND check options.", -1);
    add_item(M_ABOUT, "About DS Medic", "Version, credits and how DS Medic keeps your console safe.", -1);
    add_item(M_CHANGELOG, "What's New / Changelog", "What changed in each version of DS Medic.", -1);
    add_item(M_UPDATES, "Check for Updates",
             "Asks your DS Medic server for a newer version and puts it on the card after checking it. With no "
             "server, a QR code opens the releases page on your phone.",
             -1);
    add_item(M_EXIT, "Exit", "Return to the loader.", -1);
}

static void main_top(int idx)
{
    const menu_item *it = &g_items[idx];
    top_header();
    top_identity(56);
    int fails = 0;
    int overall = app_overall(&fails);
    if (overall >= 0)
    {
        char b[64];
        snprintf(b, sizeof(b), "Health score %d/100 " G_BULLET " %s", overall, dm_verdict(overall));
        ui_text_center(SCR_TOP, &font_bold, SCR_W / 2, 84, ui_score_color(overall), b);
    }
    else
        ui_text_center(SCR_TOP, &font_small, SCR_W / 2, 86, C_DIMMER, "No checks run yet");
    ui_round_rect(SCR_TOP, 6, 100, SCR_W - 12, 88, C_PANEL);
    ui_text(SCR_TOP, &font_bold, 14, 104, C_ACC_L, it->label);
    char lines[5][64];
    int n = ui_wrap(it->desc, 39, lines, 5);
    for (int i = 0; i < n; i++)
        ui_text(SCR_TOP, &font_small, 14, 120 + i * 11, C_TEXT, lines[i]);
    if (it->sec >= 0 && A.sec[it->sec].ran)
    {
        const dm_section *s = &A.sec[it->sec];
        int x = 14;
        x += ui_status_tag(SCR_TOP, x, 175, s->status) + 4;
        char b[64];
        if (s->scored && s->score >= 0)
            snprintf(b, sizeof(b), "%d " G_BULLET " %s", s->score, s->summary);
        else
            snprintf(b, sizeof(b), "%s", s->summary);
        ui_textn(SCR_TOP, &font_small, x, 175, C_DIM, b, (SCR_W - 14 - x) / 6);
    }
}

// rerun helpers for the result viewer
static void rr_nand(int i)
{
    (void)i;
    run_nand(A.thorough);
}
static void rr_storage(int i)
{
    (void)i;
    run_storage(A.thorough);
}
static void rr_speed(int i)
{
    (void)i;
    run_speed();
}
static void rr_firmware(int i)
{
    (void)i;
    run_firmware();
}
static void rr_clock(int i)
{
    (void)i;
    run_clock();
}
static void rr_memory(int i)
{
    (void)i;
    run_memory(true);
}
static void rr_setup(int i)
{
    (void)i;
    run_setup();
}
static void rr_slots(int i)
{
    (void)i;
    run_slots();
}

static void settings_menu(void)
{
    static int sel = 0;
    for (;;)
    {
        char l0[48], l1[48], l2[48], l3[48], l4[48], l5[64], l6[48], tl[40];
        snprintf(l0, sizeof(l0), "Privacy mode: %s", A.privacy ? "ON" : "OFF");
        snprintf(l1, sizeof(l1), "Thorough checks: %s", A.thorough ? "ON" : "OFF");
        snprintf(l2, sizeof(l2), "Verify DSiWare in NAND: %s", A.hash_dsiware ? "ON" : "OFF");
        bool diag_on = A.set.diag_consent == DM_CONSENT_IN;
        snprintf(l3, sizeof(l3), "Diagnostics: %s", diag_on ? "ON" : "OFF");
        snprintf(l4, sizeof(l4), "Ask after tests: %s", A.set.ask_after_tests ? "ON" : "OFF");
        theme_label(tl, sizeof(tl));
        snprintf(l5, sizeof(l5), "Colours: %s", tl);
        snprintf(l6, sizeof(l6), "Results: %s", A.set.simple ? "In plain words" : "Detailed list");
        menu_item items[] = {
            { l0,
              "ON: serial numbers, MAC address, IP address, network names and the user name are masked in reports "
              "(recommended when posting a report online).",
              -1, false, NULL },
            { l1,
              "ON: the NAND and storage checks also walk every folder and verify every file chain (slower). The "
              "Full Report asks each time.",
              -1, false, NULL },
            { l2,
              "ON: the NAND Health check also hashes every installed DSiWare title, not only system titles. Slower "
              "on a full NAND.",
              -1, A.basic, "Only used in DSi mode." },
            { l3,
              "ON: DS Medic may ask to upload results after a test, to help improve the app. Nothing is sent "
              "without your OK, and the data is never shared or used against you.",
              -1, false, NULL },
            { l4, "ON: after a test, DS Medic asks \"Upload info?\". OFF: send reports yourself from the main menu.",
              -1, !diag_on, "Turn Diagnostics on first." },
            { "Diagnostics details",
              "Your anonymous device ID, the server, how many reports were sent and how many wait on the card.", -1,
              false, NULL },
            { l5,
              "A: the next colour theme. Console colour follows the favourite colour chosen in the console's own "
              "settings. The choice is kept on the card.",
              -1, false, NULL },
            { l6,
              "In plain words: after the checks, one word for each part of the console (Good, Check this, "
              "Problem) and what to do. Y on the results switches too.",
              -1, false, NULL },
        };
        int c = menu_pick("Settings", items, (int)DM_ARRAY_LEN(items), &sel, NULL);
        if (c < 0)
            return;
        if (c == 0)
        {
            A.privacy = !A.privacy;
            A.info_built = false;
        }
        else if (c == 1)
            A.thorough = !A.thorough;
        else if (c == 2)
            A.hash_dsiware = !A.hash_dsiware;
        else if (c == 3)
            diag_settings_toggle();
        else if (c == 4)
        {
            A.set.ask_after_tests = !A.set.ask_after_tests;
            app_settings_save();
        }
        else if (c == 5)
            diag_details();
        else if (c == 6)
            theme_next();
        else if (c == 7)
        {
            A.set.simple = !A.set.simple;
            app_settings_save();
        }
    }
}

static void about(void)
{
    char t[600];
    snprintf(t, sizeof(t),
             "DS Medic %s - %s\nA DS, DS Lite and DSi health checker, inspired by WiiMedic.\n\nThe checks only "
             "read. Repair Mode asks before every change, keeps undo data, verifies its work and undoes a failed "
             "repair. Use it at your own risk.\n\nBuilt with %s (libnds, DSWiFi). Fonts: X11 misc-fixed.",
             DM_VERSION_STR, DM_EDITION_NAME, DM_SDK_VERSION);
    msg_box("About DS Medic", t);
}

static void basic_notice(void)
{
    char t[400];
    if (A.con.dsi_family)
        snprintf(t, sizeof(t),
                 "This %s is running DS Medic in DS mode, so the DSi features (NAND, cameras, DSi SD slot) cannot "
                 "be reached.\n\nThe Basic Health Check is used. For the full check, start DS Medic in DSi mode "
                 "(TWiLight Menu++ or Unlaunch).",
                 A.con.short_name);
    else
        snprintf(t, sizeof(t),
                 "A %s was detected. It has no NAND, cameras or SD slot, so DS Medic uses the stripped-down Basic "
                 "Health Check, plus every test that applies to this console.",
                 A.con.name);
    msg_box("Basic Health Check", t);
}

// Short names for the diagnostics report ("after-test:nand").
static const char *const k_menu_keys[M_COUNT] = {
    [M_QUICK] = "quick",     [M_REPAIR] = "repair",   [M_TOOLS] = "tools",     [M_BATTERY] = "battery",   [M_NAND] = "nand",       [M_STORAGE] = "storage",
    [M_SPEED] = "speed",     [M_FIRMWARE] = "firmware", [M_POWER] = "power",   [M_CLOCK] = "clock",
    [M_MEMORY] = "memory",   [M_TOUCH] = "touch",     [M_BUTTONS] = "buttons", [M_DISPLAY] = "display",
    [M_AUDIO] = "audio",     [M_CAMERAS] = "cameras", [M_WIFI] = "wifi",       [M_NETWORK] = "network",
    [M_SETUP] = "setup",     [M_SLOTS] = "slots",     [M_MORE] = "more",       [M_SYSINFO] = "sysinfo",
    [M_REPORT] = "report",
    [M_DIAG] = "diag",       [M_FEEDBACK] = "feedback", [M_SETTINGS] = "settings", [M_ABOUT] = "about",   [M_CHANGELOG] = "changelog",
    [M_UPDATES] = "updates", [M_EXIT] = "exit",
};

static const menu_footer k_diag_button = { "SELECT: Send device diagnostics info?", K_SELECT };

static void main_menu(void)
{
    int sel = 0;
    for (;;)
    {
        build_menu();
        int c = menu_pick_ex("DS Medic", g_items, g_nitems, &sel, main_top, &k_diag_button);
        if (c == MENU_FOOTER)
        {
            diag_menu();
            continue;
        }
        if (c < 0)
            continue; // B on the main menu does nothing
        menu_id id = (menu_id)g_ids[c];
        uint32_t gen = A.result_gen;
        switch (id)
        {
        case M_QUICK:
            quick_check();
            break;
        case M_REPAIR:
            repair_mode();
            break;
        case M_TOOLS:
            tools_menu();
            break;
        case M_BATTERY:
            battery_health_test();
            break;
        case M_NAND:
            if (run_nand(A.thorough || A.hash_dsiware))
                view_section(&A.sec[SEC_NAND], rr_nand);
            break;
        case M_STORAGE:
            if (run_storage(A.thorough))
                view_section(&A.sec[SEC_STORAGE], rr_storage);
            break;
        case M_SPEED:
            if (run_speed())
                view_section(&A.sec[SEC_SPEED], rr_speed);
            break;
        case M_FIRMWARE:
            run_firmware();
            view_section(&A.sec[SEC_FIRMWARE], rr_firmware);
            break;
        case M_POWER:
            power_menu();
            break;
        case M_CLOCK:
            if (run_clock())
                view_section(&A.sec[SEC_CLOCK], rr_clock);
            break;
        case M_MEMORY:
            if (run_memory(true))
                view_section(&A.sec[SEC_MEMORY], rr_memory);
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
            view_section(&A.sec[SEC_SETUP], rr_setup);
            break;
        case M_SLOTS:
            run_slots();
            view_section(&A.sec[SEC_SLOTS], rr_slots);
            break;
        case M_MORE:
            more_tests_menu();
            break;
        case M_SYSINFO:
            sysinfo_screen();
            break;
        case M_REPORT:
            full_report();
            break;
        case M_DIAG:
            diag_menu();
            break;
        case M_FEEDBACK:
            feedback_menu();
            break;
        case M_SETTINGS:
            settings_menu();
            break;
        case M_ABOUT:
            about();
            break;
        case M_CHANGELOG:
            changelog_screen();
            break;
        case M_UPDATES:
            update_check();
            break;
        case M_EXIT:
            if (ask_yes_no("Exit", "Leave DS Medic and return to the loader?", "Exit", "Stay"))
                return;
            break;
        default:
            break;
        }
        if (A.result_gen != gen && id != M_DIAG)
            diag_after_test(k_menu_keys[id] ? k_menu_keys[id] : "menu");
    }
}

int main(int argc, char **argv)
{
    plat_init(argc, argv);
    A.boot_us = dm_time_us();
    A.privacy = true;
    app_settings_load();
    theme_apply(); // from a quick look at the firmware settings; again once they are checked
    app_random(&A.session, sizeof(A.session));
    splash_draw("Identifying your console...", 0);
    plat_frame();
    plat_snapshot("splash");
    app_identify();
    theme_apply();
    // short animated pause so the logo can be seen
    for (int f = 0; f < 50; f++)
    {
        if (f % 3 == 0)
            splash_draw(A.con.name[0] ? A.con.name : "Ready", f / 3);
        plat_frame();
        if (plat_in()->down & (K_A | K_B | K_START | K_TOUCH))
            break;
    }
    if (A.basic)
        basic_notice();
    repair_startup_check(); // an interrupted repair is undone first
    bootguard_startup();    // then TWiLight Menu++'s autorun is turned off again
    diag_startup();         // first start: the diagnostics question
    whats_new_startup();    // after an update: what changed
    main_menu();
    plat_exit();
    return 0;
}
