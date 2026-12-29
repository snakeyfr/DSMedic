// DS Medic - the list of all checks and tests (catalog.h).
//
// "how" says in plain words what is really done. SOURCES.md has the public
// source behind each of them.
// SPDX-License-Identifier: MIT
#include "catalog.h"
#include "app.h"

#include <string.h>

const part_info catalog_parts[PART_COUNT] = {
    [PART_DISPLAY] = { "Display", NULL, ICO_DISPLAY,
                       "Test pictures for stuck or dark dots, colour faults and flicker, plus a backlight test." },
    [PART_TOUCH] = { "Touch", "Touch Screen", ICO_TOUCH,
                     "Accuracy, a steady hold, places that do not answer, and a live view." },
    [PART_BUTTONS] = { "Buttons", "Buttons & Hinge", ICO_BUTTONS,
                       "Every button and the lid sensor, read at high speed to find contacts that bounce." },
    [PART_SOUND] = { "Sound", NULL, ICO_AUDIO, "Both speakers, the microphone, and a lab to look closer." },
    [PART_CAMERAS] = { "Cameras", NULL, ICO_CAMERA, "The live picture of both cameras, with image checks." },
    [PART_WIFI] = { "Wi-Fi", NULL, ICO_WIFI, "The networks around you, and a test of your internet connection." },
    [PART_CARD] = { "Card", "Memory Card", ICO_SD,
                    "What is on the memory card, what is wrong with it, and how fast it is." },
    [PART_NAND] = { "NAND", "NAND Health", ICO_NAND,
                    "The DSi's internal memory: bad blocks, system files, titles and Unlaunch. It only reads." },
    [PART_POWER] = { "Power", "Battery & Power", ICO_POWER,
                     "The battery's gauge, the charger, the power light, and how long a full battery lasts." },
    [PART_CHIPS] = { "Chips", "Chips & Memory", ICO_CHIP,
                     "What is inside: processors, memory, graphics, firmware and clock." },
    [PART_SLOTS] = { "Slots", "Card Slots", ICO_CARDSLOT, "The game card slot, its driver and any GBA cartridge." },
#if defined(DM_EDITION_DSPICO)
    [PART_SETUP] = { "DSpico", "Setup Check: your DSpico", ICO_SETUP,
                     "Your DSpico: its driver, the Pico Launcher and Pico Loader files, and what works with it." },
#elif defined(DM_EDITION_FLASHCART)
    [PART_SETUP] = { "Flashcart", "Setup Check: your flashcart", ICO_SETUP,
                     "Your flashcart: which card it is, its driver, its menu's files and what works with it." },
#else
    [PART_SETUP] = { "TWiLight", "Setup Check: TWiLight Menu++", ICO_SETUP,
                     "TWiLight Menu++: its folder and settings, nds-bootstrap, Unlaunch and common mistakes." },
#endif
    [PART_LIVE] = { "Live", "Live Monitor", ICO_LIVE,
                    "What the console measures right now, as numbers that change while you look." },
    [PART_STRESS] = { "Stress", "Stress Test", ICO_STRESS,
                       "Repeats the checks for hours and counts every error, to find faults that come and go." },
};

const check_info catalog[] = {
    // ---- the screens ------------------------------------------------------------------------------------------------
    { "display", PART_DISPLAY, 0, SEC_DISPLAY, ICO_DISPLAY, "display", "Display",
      "Test pictures for stuck or dark dots, colour faults and flicker, plus a backlight test.",
      "No program can see a screen. DS Medic shows the pictures, you look at them, and your answers are the result.",
      .run = test_display },
    { "screenlab", PART_DISPLAY, 0, NO_RESULT, ICO_SCREENLAB, NULL, "Screen Lab",
      "Pictures as monitor testers use them: black and white level, gradients, sharpness, ghosting and more.", NULL,
      .open = screen_lab },
    { "hinge", PART_DISPLAY, 0, SEC_HINGE, ICO_HINGE, "hinge", "Hinge Cable Test",
      "Colour bars on both screens. Move the lid and watch whether a screen flickers.",
      "The cable of the upper screen runs through the hinge. DS Medic shows colour bars while you move the lid, and asks "
      "what you saw.",
      .run = test_hinge },
    // ---- touch screen and buttons -----------------------------------------------------------------------------------
    { "touch", PART_TOUCH, 0, SEC_TOUCH, ICO_TOUCH, "touch", "Touch Screen",
      "Accuracy, a steady hold and places that do not answer, one after the other. About a minute.",
      "Compares where you touch with where the targets are, and how much a held stylus wanders. 10 pixels are about "
      "2.4 mm.",
      .run = test_touch, .label = "Run all touch tests" },
    { "touch1", PART_TOUCH, 0, NO_RESULT, ICO_TARGET, "touch", "Accuracy (9 targets)",
      "Touch nine targets. Measures how far off each touch lands.", NULL, .open = touch_accuracy },
    { "touch2", PART_TOUCH, 0, NO_RESULT, ICO_HOLD, "touch", "Steady hold",
      "Hold the stylus still for 3 seconds. Measures how much the position moves.", NULL, .open = touch_steady },
    { "touch3", PART_TOUCH, 0, NO_RESULT, ICO_DRAW, "touch", "Paint the screen",
      "Go over the whole screen. Finds spots that do not answer.", NULL, .open = touch_paint },
    { "touch4", PART_TOUCH, 0, NO_RESULT, ICO_LIVE, NULL, "Live view",
      "Shows the readings of the touch controller while you touch.", NULL, .open = touch_live },
    { "input", PART_BUTTONS, 0, SEC_INPUT, ICO_BUTTONS, "buttons", "Buttons & Hinge",
      "Every button and the lid sensor, read at high speed to find contacts that bounce.",
      "Reads the buttons hundreds of times per frame. A second contact 10 to 25 ms after letting go counts as a bounce: "
      "good switches are quiet by then.",
      .run = test_buttons },
    // ---- sound ------------------------------------------------------------------------------------------------------
    { "audio", PART_SOUND, 0, SEC_AUDIO, ICO_AUDIO, "audio", "Audio Test",
      "Both speakers, a rising tone and the microphone.",
      "You say what you hear from the speakers. The microphone works when its level at least doubles from a quiet moment "
      "to a loud one.",
      .run = test_audio },
    { "loop", PART_SOUND, 0, SEC_LOOP, ICO_MIC, "loop", "Speaker & Mic Auto Test",
      "Plays a tone on each speaker and listens with the microphone.",
      "A tone counts as heard when the microphone's level is at least twice as high as in the quiet room before.",
      .run = test_loop },
    { "soundlab", PART_SOUND, 0, NO_RESULT, ICO_SOUNDLAB, NULL, "Sound Lab",
      "See what the microphone hears as a live spectrum, play any tone, and measure the speakers' range.", NULL,
      .open = sound_lab },
    // ---- cameras ----------------------------------------------------------------------------------------------------
    { "camera", PART_CAMERAS, NEEDS_DSI, SEC_CAMERA, ICO_CAMERA, "cameras", "Cameras",
      "The live picture of both cameras, with image checks.",
      "Counts how many pictures arrive in a second, and looks at how bright they are and how much is in them. Whether "
      "they look right is up to you.",
      .run = test_cameras },
    // ---- Wi-Fi ------------------------------------------------------------------------------------------------------
    { "wifi", PART_WIFI, 0, SEC_WIFI, ICO_WIFI, "wifi", "Wi-Fi Scan",
      "Lists the networks around you with their signal, channel and security.",
      "Listens on every channel for a few seconds. The signal is what the Wi-Fi chip says: dBm on a DSi, a number up to "
      "255 on a DS.",
      .run = test_wifi_scan },
    { "network", PART_WIFI, 0, SEC_NETWORK, ICO_NETWORK, "network", "Network Test",
      "Connects with your saved settings and tests the router, DNS, internet servers, web access and download speed.",
      "One step after the other: joins your network, then asks the router, the name server and well-known servers, and "
      "takes the time of each answer.",
      .run = test_network },
    { "signal", PART_WIFI, NEEDS_BETA(DM_FEAT_SIGNAL), NO_RESULT, ICO_SIGNAL, NULL, "Signal Meter (beta)",
      "Follows the signal of one network while you walk around, to find a good place for the console or the router.", NULL,
      .open = signal_meter },
    // ---- memory card ------------------------------------------------------------------------------------------------
    { "storage", PART_CARD, 0, SEC_STORAGE, ICO_SD, "storage", "Check the card",
      "File system, free space, both copies of the file table, cluster size and the card's identity. It only reads.",
      "Reads the partition table, both copies of the file table and the folders, and compares them with the rules of the "
      "FAT file system. It only reads.",
      .run = run_storage },
    { "speed", PART_CARD, 0, SEC_SPEED, ICO_SPEED, "speed", "Speed test",
      "Writes, checks and reads a temporary file to measure the real speed. The file is deleted afterwards.",
      "Writes a file, reads it back and compares every byte. Then it reads small pieces from random places, as games do.",
      .run = run_speed },
    { "fakecard", PART_CARD, 0, NO_RESULT, ICO_FAKE, "fakecard", "Fake card test",
      "Finds cards that hold less than they say. Writes to free places all over the card, reads them again and puts back "
      "what was there.",
      NULL, .open = fake_card_test },
    { "readtest", PART_CARD, NEEDS_BETA(DM_FEAT_READTEST), NO_RESULT, ICO_READ, "readtest", "Read Test (beta)",
      "Reads the card and counts the sectors that it does not give back. It never writes.", NULL, .open = read_test },
    { "file", PART_CARD, NEEDS_BETA(DM_FEAT_FILES), NO_RESULT, ICO_FILE, NULL, "File Check (beta)",
      "Size and checksums of any file on the card, to compare it with the one of a download. Finds .nds files that were "
      "cut off.",
      NULL, .open = file_check },
    { "space", PART_CARD, NEEDS_BETA(DM_FEAT_SPACE), NO_RESULT, ICO_SPACE, NULL, "Card Space (beta)",
      "Which folders and files take the most room on the card.", NULL, .open = card_space },
    // ---- a DSi's internal memory ------------------------------------------------------------------------------------
    { "nand", PART_NAND, NEEDS_DSI, SEC_NAND, ICO_NAND, "nand", "NAND Health",
      "The DSi's internal memory: bad blocks, system files, titles and Unlaunch. It only reads.",
      "Reads every block of the chip. One that fails twice in a row is bad. Then it follows the file systems and works "
      "out the checksums of the system files again. It only reads.",
      .run = run_nand },
    // ---- power ------------------------------------------------------------------------------------------------------
    { "power", PART_POWER, 0, SEC_POWER, ICO_BATTERY, "power", "Check battery & power",
      "The battery's gauge, the charger and the power chip.",
      "Asks the power chip. It knows a few steps of the battery's charge, and no voltage or current. How worn a battery "
      "is, only the Battery Test can tell.",
      .run = run_power },
    { "battery", PART_POWER, 0, NO_RESULT, ICO_CLOCK, "battery", "Battery Test",
      "Measures how long a full battery lasts, which takes hours, and puts the time next to Nintendo's for a new one.",
      NULL, .open = battery_test },
    { "light", PART_POWER, NEEDS_LIGHT, NO_RESULT, ICO_LED, "power", "Power LED test",
      "Changes the power light for a few seconds, to see whether it works.", NULL, .open = power_led_test },
    // ---- chips ------------------------------------------------------------------------------------------------------
    { "chips", PART_CHIPS, 0, SEC_CHIPS, ICO_CHIP, "chips", "Chip Test",
      "The parts of the main chip that nobody sees: maths unit, timers, memory copying, video memory and 3D graphics.",
      "Gives each unit work whose result is known, and compares. An answer that DS Medic did not expect is shown as "
      "\"not sure\", because it was only tried in an emulator.",
      .run = run_chips },
    { "memory", PART_CHIPS, 0, SEC_MEMORY, ICO_MEMORY, "memory", "Memory Test",
      "The free main RAM, the video memory and the small fast memories, with seven patterns.",
      "Writes patterns past the cache and reads them back: every line and every cell, also whether cells disturb each "
      "other and keep what they hold for 10 seconds.",
      .run = run_memory },
    { "firmware", PART_CHIPS, 0, SEC_FIRMWARE, ICO_FIRMWARE, "firmware", "Firmware & Settings",
      "The firmware chip: both copies of your settings, the calibration of Wi-Fi and touch screen, and their checksums.",
      "Reads the firmware chip and works out its checksums again: the header, your settings, the Wi-Fi data and the saved "
      "connections.",
      .run = run_firmware },
    { "clock", PART_CHIPS, 0, SEC_CLOCK, ICO_CLOCK, "clock", "Clock (RTC)",
      "Whether the clock ticks right, has a valid date and did not lose power.",
      "Reads the clock chip twice, 2.3 seconds apart. Its own flags say whether it was without power.",
      .run = run_clock },
    { "drift", PART_CHIPS, 0, SEC_DRIFT, ICO_TARGET, "drift", "Clock Accuracy",
      "Times the clock for 1 or 5 minutes and tells you how many seconds a day it gains or loses.",
      "Two quartz crystals against each other: the clock chip's and the processor's. Good ones differ by about 20 "
      "millionths, which is 2 seconds a day.",
      .run = test_drift },
    // ---- slots and setup --------------------------------------------------------------------------------------------
    { "slots", PART_SLOTS, 0, SEC_SLOTS, ICO_CARDSLOT, "slots", "Slot-1 / Slot-2",
      "The game card slot, the card driver (DLDI) and any GBA cartridge.",
      "Reads the title page in a cartridge and works out its checksum again. Dirty contacts often make it wrong.",
      .run = run_slots },
    { "gamecard", PART_SLOTS, NEEDS_DSI | NEEDS_BETA(DM_FEAT_GAMECARD), NO_RESULT, ICO_REPEAT, NULL,
      "Game Card Test (beta)",
      "Finds dirty contacts: reads the title page of a game card again and again and compares. It only reads.", NULL,
      .open = game_card_test },
    { "setup", PART_SETUP, 0, SEC_SETUP, ICO_SETUP, "setup", "Setup Check", "What is set up on the card, and common mistakes.",
      "Looks for the files that your menu and its loader need, in the places that their own guides name.",
      .run = run_setup },
    // ---- for hours, and for looking on ------------------------------------------------------------------------------
    { "stress", PART_STRESS, 0, SEC_STRESS, ICO_STRESS, "stress", "Stress Test",
      "Repeats the checks for hours and counts every error, to find faults that come and go.",
      "Runs the memory, chip, firmware and card checks in turn, until you stop it. Every error counts, also when the next "
      "round is fine.",
      .run = test_stress },
    { "live", PART_LIVE, 0, NO_RESULT, ICO_LIVE, NULL, "Live Monitor",
      "What the console measures right now, as numbers that change while you look.", NULL, .open = live_monitor },
};
const int catalog_size = DM_ARRAY_LEN(catalog);

const check_info *catalog_find(const char *id)
{
    for (int i = 0; i < catalog_size; i++)
        if (!strcmp(catalog[i].id, id))
            return &catalog[i];
    return NULL;
}

const check_info *catalog_of(int sec)
{
    for (int i = 0; i < catalog_size; i++)
        if (catalog[i].sec == sec)
            return &catalog[i];
    return NULL;
}

ui_icon_id catalog_icon(const char *id)
{
    static const struct
    {
        const char *id;
        ui_icon_id icon;
    } k_pages[] = {
        { "i_console", ICO_CONSOLE }, { "i_cpu", ICO_CHIP },      { "i_fw", ICO_FIRMWARE }, { "i_wifi", ICO_WIFI },
        { "i_power", ICO_BATTERY },   { "i_clock", ICO_CLOCK },   { "i_storage", ICO_SD },  { "i_nand", ICO_NAND },
        { "i_slots", ICO_CARDSLOT },  { "i_regs", ICO_LIST },     { "i_soft", ICO_STACK },  { "about", ICO_HEART },
        { "ai", ICO_ROBOT },          { "changelog", ICO_BELL },  { "history", ICO_HISTORY }, { "data", ICO_SEND },
        { "repairs", ICO_WRENCH },    { "file", ICO_FILE },
    };
    const check_info *c = catalog_find(id);
    if (c)
        return c->icon;
    for (unsigned i = 0; i < DM_ARRAY_LEN(k_pages); i++)
        if (!strcmp(k_pages[i].id, id))
            return k_pages[i].icon;
    return ICO_INFO;
}

// ---------------------------------------------------------------------------
// what this console can do

bool check_possible(const check_info *c, char *why, size_t len)
{
    if (why)
        why[0] = 0;
    if (c->needs >> 4 && !unlocked((dm_feature)((c->needs >> 4) - 1)))
        return false;
    if ((c->needs & NEEDS_LIGHT) && !power_led_can())
        return false;
    if (!(c->needs & NEEDS_DSI) || app_dsi())
        return true;
    // a DSi in DS mode: say which start would do it
    if (why && !DM_DS_ONLY && A.con.dsi_family && !A.con.is_3ds)
        app_cannot(DM_NEED_DSI, why, len);
    return false;
}

int part_checks(part_id p, const check_info *out[PART_CHECKS_MAX])
{
    int n = 0;
    for (int i = 0; i < catalog_size && n < PART_CHECKS_MAX; i++)
        if (catalog[i].part == p && check_possible(&catalog[i], NULL, 0))
            out[n++] = &catalog[i];
    return n;
}

const char *part_title(part_id p)
{
    return catalog_parts[p].name ? catalog_parts[p].name : catalog_parts[p].label;
}

bool part_possible(part_id p, char *why, size_t len)
{
    const check_info *list[PART_CHECKS_MAX];
    if (why)
        why[0] = 0;
    if (part_checks(p, list))
        return true;
    for (int i = 0; i < catalog_size; i++)
        if (catalog[i].part == p)
            return check_possible(&catalog[i], why, len);
    return false;
}

uint32_t part_results(part_id p)
{
    uint32_t secs = 0;
    for (int i = 0; i < catalog_size; i++)
        if (catalog[i].part == p && catalog[i].sec != NO_RESULT)
            secs |= SEC_BIT(catalog[i].sec);
    return secs;
}

// ---------------------------------------------------------------------------
// opening one

static void run_and_show(const check_info *c)
{
    // the memory test has a short version only for the health checks
    if (c->run(A.set.thorough || c->sec == SEC_MEMORY) && A.sec[c->sec].ran)
        view_check(c->sec);
}

void check_open(const check_info *c)
{
    const uint32_t gen = A.result_gen;
    if (c->run)
        run_and_show(c);
    else
        c->open();
    after_action(gen, c->key);
}

void part_open(part_id p)
{
    const check_info *checks[PART_CHECKS_MAX];
    const int n = part_checks(p, checks);
    static int sel[PART_COUNT];
    menu_item items[PART_CHECKS_MAX];
    if (n == 1)
    {
        check_open(checks[0]);
        return;
    }
    for (int i = 0; i < n; i++)
        items[i] = (menu_item){ .label = checks[i]->label ? checks[i]->label : checks[i]->name,
                                .icon = checks[i]->icon, .sec = checks[i]->sec, .desc = checks[i]->what };
    int i;
    while (!A.leave && (i = menu_pick(part_title(p), items, n, &sel[p], NULL)) >= 0)
        check_open(checks[i]);
}
