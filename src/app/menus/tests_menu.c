// DS Medic - All Tests: twelve buttons, one for each part of the console.
//
// Parts with several checks (the card, Wi-Fi, the insides) open a short list
// first. What this console or this start can't do is left out, or shown
// dimmed with the reason.
// SPDX-License-Identifier: MIT
#include "app.h"

#include <string.h>

// ---------------------------------------------------------------------------
// checks that run by themselves: run one, then show its result

static void do_nand(void)
{
    if (run_nand(A.thorough))
        view_check(SEC_NAND);
}

static void do_storage(void)
{
    if (run_storage(A.thorough))
        view_check(SEC_STORAGE);
}

static void do_speed(void)
{
    if (run_speed())
        view_check(SEC_SPEED);
}

static void do_firmware(void)
{
    run_firmware();
    view_check(SEC_FIRMWARE);
}

static void do_memory(void)
{
    if (run_memory(true))
        view_check(SEC_MEMORY);
}

static void do_clock(void)
{
    if (run_clock())
        view_check(SEC_CLOCK);
}

static void do_slots(void)
{
    run_slots();
    view_check(SEC_SLOTS);
}

static void do_setup(void)
{
    run_setup();
    view_check(SEC_SETUP);
}

static void do_power(void)
{
    run_power();
    view_check(SEC_POWER);
}

// ---------------------------------------------------------------------------
// parts with several checks

#define EVERYBODY DM_FEAT_COUNT // a check that nobody has to unlock

typedef struct
{
    menu_item item;
    void (*open)(void);
    const char *key;
    dm_feature feature; // what has to be unlocked for it
} part_check;

static void part_menu(const char *title, const part_check *checks, int n, int *sel)
{
    menu_item items[8];
    const part_check *shown[8];
    int m = 0;
    for (int i = 0; i < n; i++)
        if (checks[i].feature == EVERYBODY || unlocked(checks[i].feature))
        {
            shown[m] = &checks[i];
            items[m++] = checks[i].item;
        }
    while (!A.leave)
    {
        int c = menu_pick(title, items, m, sel, NULL);
        if (c < 0)
            return;
        menu_open(shown[c]->open, shown[c]->key);
    }
}

static void card_menu(void)
{
    static const part_check k_checks[] = {
        { { "Check the card",
            "File system, free space, both copies of the file table, cluster size and the card's identity. It only "
            "reads.",
            SEC_STORAGE, false, NULL },
          do_storage, "storage", EVERYBODY },
        { { "Speed test",
            "Writes, checks and reads a temporary file to measure the real speed. The file is deleted afterwards.",
            SEC_SPEED, false, NULL },
          do_speed, "speed", EVERYBODY },
        { { "Fake card test",
            "Finds cards that hold less than they say. Writes to free places all over the card, reads them again and "
            "puts back what was there.",
            -1, false, NULL },
          fake_card_test, "fakecard", EVERYBODY },
        { { "File Check (beta)",
            "Size and checksums of any file on the card, to compare it with the one of a download. Finds .nds files "
            "that were cut off.",
            -1, false, NULL },
          file_check, NULL, DM_FEAT_FILES },
        { { "Read Test (beta)",
            "Reads the card and counts the sectors that it does not give back. It never writes.", -1, false, NULL },
          read_test, "readtest", DM_FEAT_READTEST },
        { { "Card Space (beta)", "Which folders and files take the most room on the card.", -1, false, NULL },
          card_space, NULL, DM_FEAT_SPACE },
    };
    static int sel;
    part_menu("Memory Card", k_checks, DM_ARRAY_LEN(k_checks), &sel);
}

static void wifi_menu(void)
{
    static const part_check k_checks[] = {
        { { "Wi-Fi Scan", "Lists the networks around you with their signal, channel and security.", SEC_WIFI,
            false, NULL },
          test_wifi_scan, "wifi", EVERYBODY },
        { { "Network Test",
            "Connects with your saved settings and tests the router, DNS, internet servers, web access and download "
            "speed.",
            SEC_NETWORK, false, NULL },
          test_network, "network", EVERYBODY },
        { { "Signal Meter (beta)",
            "Follows the signal of one network while you walk around, to find a good place for the console or the "
            "router.",
            -1, false, NULL },
          signal_meter, NULL, DM_FEAT_SIGNAL },
    };
    static int sel;
    part_menu("Wi-Fi", k_checks, DM_ARRAY_LEN(k_checks), &sel);
}

static void power_menu(void)
{
    static const part_check k_checks[] = {
        { { "Check battery & power", "The battery's gauge, the charger and the power chip.", SEC_POWER, false, NULL },
          do_power, "power", EVERYBODY },
        { { "Battery Test",
            "Measures how long a full battery lasts, which takes hours, and puts the time next to Nintendo's for a new "
            "one.",
            -1, false, NULL },
          battery_test, "battery", EVERYBODY },
        { { "Power LED test", "Changes the power light for a few seconds, to see whether it works.", -1, false, NULL },
          power_led_test, "power", EVERYBODY },
    };
    static int sel;
    part_menu("Battery & Power", k_checks, DM_ARRAY_LEN(k_checks) - !power_led_can(), &sel);
}

static void system_menu(void)
{
    static const part_check k_checks[] = {
        { { "Firmware & Settings",
            "The firmware chip: both copies of your settings, the calibration of Wi-Fi and touch screen, and their "
            "checksums.",
            SEC_FIRMWARE, false, NULL },
          do_firmware, "firmware", EVERYBODY },
        { { "Memory Test", "Full test of the free main RAM and the spare video RAM with several patterns.", SEC_MEMORY,
            false, NULL },
          do_memory, "memory", EVERYBODY },
        { { "Clock (RTC)", "Whether the clock ticks right, has a valid date and did not lose power.", SEC_CLOCK, false,
            NULL },
          do_clock, "clock", EVERYBODY },
        { { "Slot-1 / Slot-2", "The game card slot, the card driver (DLDI) and any GBA cartridge.", SEC_SLOTS, false,
            NULL },
          do_slots, "slots", EVERYBODY },
        { { "Game Card Test (beta)",
            "Finds dirty contacts: reads the title page of a game card again and again and compares. It only reads.",
            -1, false, NULL },
          game_card_test, NULL, DM_FEAT_GAMECARD },
    };
    static int sel;
    part_menu("System", k_checks, DM_ARRAY_LEN(k_checks) - !app_dsi(), &sel);
}

// ---------------------------------------------------------------------------
// the buttons

static app_tile g_tests[12];
static int g_ntests;

static void add_test(app_tile t)
{
    if (g_ntests < (int)DM_ARRAY_LEN(g_tests))
        g_tests[g_ntests++] = t;
}

static void list_tests(void)
{
    // a DSi in DS mode shows its own parts dimmed: they say why they can't be tested now
    static char why_dsi[320];
    bool dsi_off = !DM_DS_ONLY && A.basic && A.con.dsi_family && !A.con.is_3ds &&
                   app_cannot(DM_NEED_DSI, why_dsi, sizeof(why_dsi));
    static const char k_not_now[] =
        "Not possible on this card or in DS mode. Choose it to see why, and which cards can.";
    g_ntests = 0;
    add_test((app_tile){ .label = "Display", .icon = ICO_DISPLAY, .secs = SEC_BIT(SEC_DISPLAY), .open = test_display,
                         .key = "display",
                         .desc = "Test pictures for stuck or dark dots, colour faults and flicker, plus a backlight test." });
    add_test((app_tile){ .label = "Touch", .name = "Touch Screen", .icon = ICO_TOUCH, .secs = SEC_BIT(SEC_TOUCH),
                         .open = test_touch_menu, .key = "touch",
                         .desc = "Accuracy, a steady hold, places that do not answer, and a live view." });
    add_test((app_tile){ .label = "Buttons", .name = "Buttons & Hinge", .icon = ICO_BUTTONS,
                         .secs = SEC_BIT(SEC_INPUT), .open = test_buttons, .key = "buttons",
                         .desc = "Every button and the lid sensor, read at high speed to find contacts that bounce." });
    add_test((app_tile){ .label = "Audio", .icon = ICO_AUDIO, .secs = SEC_BIT(SEC_AUDIO), .open = test_audio,
                         .key = "audio", .desc = "Both speakers, a rising tone and the microphone." });
    if (app_dsi() || dsi_off)
        add_test((app_tile){ .label = "Cameras", .icon = ICO_CAMERA, .secs = SEC_BIT(SEC_CAMERA),
                             .open = test_cameras, .key = "cameras", .why = dsi_off ? why_dsi : NULL,
                             .desc = dsi_off ? k_not_now : "The live picture of both cameras, with image checks." });
    add_test((app_tile){ .label = "Wi-Fi", .icon = ICO_WIFI, .secs = SEC_BIT(SEC_WIFI) | SEC_BIT(SEC_NETWORK),
                         .open = wifi_menu, .desc = "The networks around you, and a test of your internet connection." });
    add_test((app_tile){ .label = app_on_dsi_sd() ? "SD Card" : "Card", .icon = ICO_SD,
                         .secs = SEC_BIT(SEC_STORAGE) | SEC_BIT(SEC_SPEED), .open = card_menu,
                         .desc = "What is on the memory card, what is wrong with it, and how fast it is." });
    if (app_dsi() || dsi_off)
        add_test((app_tile){ .label = "NAND", .name = "NAND Health", .icon = ICO_NAND, .secs = SEC_BIT(SEC_NAND),
                             .open = do_nand, .key = "nand", .why = dsi_off ? why_dsi : NULL,
                             .desc = dsi_off ? k_not_now
                                             : "The DSi's internal memory: its file systems, system files, titles and "
                                               "Unlaunch. It only reads." });
    add_test((app_tile){ .label = "Power", .name = "Battery & Power", .icon = ICO_POWER, .secs = SEC_BIT(SEC_POWER),
                         .open = power_menu, .key = "power",
                         .desc = "The battery's gauge, the charger, the power light, and how long a full battery "
                                 "lasts." });
    add_test((app_tile){ .label = "System", .icon = ICO_CHIP,
                         .secs = SEC_BIT(SEC_FIRMWARE) | SEC_BIT(SEC_MEMORY) | SEC_BIT(SEC_CLOCK) | SEC_BIT(SEC_SLOTS),
                         .open = system_menu, .desc = "What is inside: firmware, memory, clock and card slots." });
    add_test((app_tile){
#if defined(DM_EDITION_DSPICO)
        .label = "DSpico", .name = "Setup Check: your DSpico",
        .desc = "Your DSpico: its driver, the Pico Launcher and Pico Loader files, and what works with it.",
#elif defined(DM_EDITION_FLASHCART)
        .label = "Flashcart", .name = "Setup Check: your flashcart",
        .desc = "Your flashcart: which card it is, its driver, its menu's files and what works with it.",
#else
        .label = "TWiLight", .name = "Setup Check: TWiLight Menu++",
        .desc = "TWiLight Menu++: its folder and settings, nds-bootstrap, Unlaunch and common mistakes.",
#endif
        .icon = ICO_SETUP, .secs = SEC_BIT(SEC_SETUP), .open = do_setup, .key = "setup" });
    add_test((app_tile){ .label = "More", .name = "More Tests", .icon = ICO_MORE, .secs = SEC_BIT(SEC_EXTRA),
                         .open = more_tests_menu, .key = "more",
                         .desc = "Clock accuracy, an automatic speaker and microphone test, and a hinge cable "
                                 "test." });
}

static void tests_top(int i)
{
    const app_tile *t = &g_tests[i];
    top_describe(t->name ? t->name : t->label, t->desc, app_worst(t->secs));
}

void tests_menu(void)
{
    static int sel;
    while (!A.leave)
    {
        list_tests();
        int c = tiles_pick("All Tests", g_tests, g_ntests, 3, false, &sel, tests_top, NULL);
        if (c < 0)
            return;
        menu_open(g_tests[c].open, g_tests[c].key);
    }
}
