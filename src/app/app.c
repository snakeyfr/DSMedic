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
    ui_hline(SCR_BOT, 20, y0, 216, C_PINK_D);
    static const int8_t wave[] = { 0, 0, -3, 4, -18, 22, -8, 0, 3, 0 };
    int x = 20 + (beat * 4) % 176;
    for (unsigned i = 1; i < sizeof(wave); i++)
        ui_line(SCR_BOT, x + (int)(i - 1) * 4, y0 + wave[i - 1], x + (int)i * 4, y0 + wave[i], C_PINK);
    ui_text_center(SCR_BOT, &font_bold, SCR_W / 2, 112, C_TEXT, status);
    ui_text_center(SCR_BOT, &font_small, SCR_W / 2, 170, C_DIMMER, "Checks only read " G_BULLET " repairs ask first");
}

// ---------------------------------------------------------------------------
// main menu

typedef enum
{
    M_QUICK,
    M_REPAIR,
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
    M_SYSINFO,
    M_REPORT,
    M_SETTINGS,
    M_ABOUT,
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

static void build_menu(void)
{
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
    if (!A.basic)
        add_item(M_NAND, "NAND Health",
                 "Reads the whole internal NAND (read-only): partitions, file systems, system files, title hashes, "
                 "Unlaunch and bricking risks.",
                 SEC_NAND);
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
    add_item(M_WIFI, "Wi-Fi Scan", "Lists nearby networks with signal, channel and security, and finds the best channel.",
             SEC_WIFI);
    add_item(M_NETWORK, "Network Test",
             "Connects with your saved settings and tests the router, DNS, internet servers, web access and "
             "download speed.",
             SEC_NETWORK);
    add_item(M_SETUP, "Setup Check",
#ifdef DM_EDITION_PICO
             "Checks the DSpico card setup: Pico Launcher and Pico Loader files, DLDI, folders and common mistakes.",
#else
             "Checks the TWiLight Menu++ setup: _nds folder, settings, nds-bootstrap, Unlaunch and common mistakes.",
#endif
             SEC_SETUP);
    add_item(M_SLOTS, "Slot-1 / Slot-2", "Game card slot power state, the DLDI driver and any GBA cartridge.",
             SEC_SLOTS);
    add_item(M_SYSINFO, "System Info",
             "Every detail DS Medic can read: model, CPU, memory, firmware, Wi-Fi, power, clock, storage, NAND, "
             "registers and software.",
             -1);
    add_item(M_REPORT, "Generate Full Report",
             "Runs every automatic check and saves DSMedic_Report.txt on the card, ready to share for help.", -1);
    add_item(M_SETTINGS, "Settings", "Privacy mode for reports and NAND check options.", -1);
    add_item(M_ABOUT, "About DS Medic", "Version, credits and how DS Medic keeps your console safe.", -1);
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
    ui_text(SCR_TOP, &font_bold, 14, 104, C_PINK_L, it->label);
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
        char l0[48], l1[48], l2[48];
        snprintf(l0, sizeof(l0), "Privacy mode: %s", A.privacy ? "ON" : "OFF");
        snprintf(l1, sizeof(l1), "Thorough checks: %s", A.thorough ? "ON" : "OFF");
        snprintf(l2, sizeof(l2), "Verify DSiWare in NAND: %s", A.hash_dsiware ? "ON" : "OFF");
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
        };
        int c = menu_pick("Settings", items, 3, &sel, NULL);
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

static void main_menu(void)
{
    int sel = 0;
    for (;;)
    {
        build_menu();
        int c = menu_pick("DS Medic", g_items, g_nitems, &sel, main_top);
        if (c < 0)
            continue; // B on the main menu does nothing
        switch ((menu_id)g_ids[c])
        {
        case M_QUICK:
            quick_check();
            break;
        case M_REPAIR:
            repair_mode();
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
        case M_SYSINFO:
            sysinfo_screen();
            break;
        case M_REPORT:
            full_report();
            break;
        case M_SETTINGS:
            settings_menu();
            break;
        case M_ABOUT:
            about();
            break;
        case M_EXIT:
            if (ask_yes_no("Exit", "Leave DS Medic and return to the loader?", "Exit", "Stay"))
                return;
            break;
        default:
            break;
        }
    }
}

int main(int argc, char **argv)
{
    plat_init(argc, argv);
    A.boot_us = dm_time_us();
    A.privacy = true;
    splash_draw("Identifying your console...", 0);
    plat_frame();
    plat_snapshot("splash");
    app_identify();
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
    main_menu();
    plat_exit();
    return 0;
}
