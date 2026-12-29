// DS Medic - what the app's screens share: the state of the app (A), and which
// file does what. The folders:
//
//   ui/       drawing, and what screens are       tests/    tests that need the user
//             made of (ui/page.h)                 repair/   repairs and NAND backups
//   tabs/     the start screen's five tabs        online/   Wi-Fi, the DS Medic server, reports,
//   menus/    settings, About and the like                  updates and tools
//   checks/   checks that run by themselves,
//             and their results
//
// catalog.h is the list of all checks and tests.
//
// src/core knows what is right and what is wrong on a console; src/plat talks
// to the hardware. The app connects the two with the user.
// SPDX-License-Identifier: MIT
#ifndef DM_APP_H
#define DM_APP_H

#include "battery_run.h"
#include "board.h"
#include "capacity.h"
#include "gamecard.h"
#include "carts.h"
#include "clock.h"
#include "console.h"
#include "diag.h"
#include "dm_common.h"
#include "dsinand.h"
#include "extratests.h"
#include "firmware.h"
#include "http.h"
#include "iotests.h"
#include "memtest.h"
#include "nandblocks.h"
#include "net.h"
#include "plat.h"
#include "power.h"
#include "readtest.h"
#include "repair.h"
#include "report.h"
#include "reportfile.h"
#include "settings.h"
#include "fixes.h"
#include "flashcart.h"
#include "storage.h"
#include "touch.h"
#include "ui/page.h"
#include "unlock.h"

// Paths on the card ("sd:/DSMedic/..." on the console, longer in the simulator).
#define DM_PATH_MAX 256
#define DM_ERRORS_MAX 16
// How many automatic checks run before a version comes out, at the least:
// also on the website and the GitHub page.
#define DM_CHECKS_TEXT "11,000"

// Three builds of the same program, one for each way to start it:
//   twl        from the SD card of a DSi, 3DS or 2DS (TWiLight Menu++, Unlaunch): everything
//   dspico     from a DSpico, which starts programs in DSi mode too: everything on a DSi, and what a DS has
//              everywhere else
//   flashcart  from any other flashcart. Those start programs in DS mode, so it leaves out what only a DSi has
#if defined(DM_EDITION_DSPICO)
#define DM_EDITION_NAME "DSpico build"
#define DM_EDITION_SHORT "DSpico"
#define DM_EDITION_KEY "dspico" // as the DS Medic server knows it
#define DM_EDITION_FILE "DSMedic_DSpico.nds"
#define DM_EDITION_COLOR RGB15C(0x4F, 0xDC, 0x9A) // its name on the first screen; the ROM icon has it too
#define DM_DS_ONLY 0
#elif defined(DM_EDITION_FLASHCART)
#define DM_EDITION_NAME "Flashcart build"
#define DM_EDITION_SHORT "Flashcart"
#define DM_EDITION_KEY "flashcart"
#define DM_EDITION_FILE "DSMedic_Flashcart.nds"
#define DM_EDITION_COLOR RGB15C(0xFF, 0x9A, 0x55)
#define DM_DS_ONLY 1
#else
#define DM_EDITION_NAME "TWiLight Menu++ build"
#define DM_EDITION_SHORT "TWiLight"
#define DM_EDITION_KEY "twl"
#define DM_EDITION_FILE "DSMedic_TWL.nds"
#define DM_EDITION_COLOR RGB15C(0x6E, 0xB4, 0xFF)
#define DM_DS_ONLY 0
#endif

#ifndef DM_SDK_VERSION
#define DM_SDK_VERSION "BlocksDS"
#endif

// The checks, each with its own result
typedef enum
{
    SEC_NAND = 0,
    SEC_FIRMWARE,
    SEC_STORAGE,
    SEC_SPEED,
    SEC_POWER,
    SEC_CLOCK,
    SEC_MEMORY,
    SEC_CHIPS,
    SEC_TOUCH,
    SEC_INPUT,
    SEC_DISPLAY,
    SEC_HINGE, // the cable in it
    SEC_AUDIO,
    SEC_LOOP, // speakers to microphone
    SEC_CAMERA,
    SEC_WIFI,
    SEC_NETWORK,
    SEC_SETUP,
    SEC_SLOTS,
    SEC_DRIFT, // how exact the clock is
    SEC_STRESS,
    SEC_COUNT
} sec_id;
#define SEC_BIT(id) (1u << (id))

// System Info pages
typedef enum
{
    INFO_CONSOLE = 0,
    INFO_CPUMEM,
    INFO_FIRMWARE,
    INFO_WIFI,
    INFO_POWER,
    INFO_CLOCK,
    INFO_STORAGE,
    INFO_NAND,
    INFO_SLOTS,
    INFO_REGS,
    INFO_SOFTWARE,
    INFO_COUNT
} info_id;

typedef struct
{
    // identity
    dm_hwinfo hw;
    uint8_t *fw;
    uint32_t fw_size;
    dm_fw_info fwi;
    bool fw_read_ok;
    bool identified; // app_identify() has run
    bool leave;      // DS Medic is to end
    dm_console con;
    dm_flashcart fc; // the card DS Medic runs from
    bool basic;      // stripped-down health check: DS mode, or the Flashcart build
    bool privacy;    // mask identifiers in the report
    uint64_t boot_us;

    dm_section sec[SEC_COUNT];
    dm_section info[INFO_COUNT];
    bool info_built;

    // cached analysis results
    dm_nand *nand;
    bool nand_done;
    dm_blocks *blocks; // the last check for bad blocks, NULL before that
    uint8_t nand_raw0[512];
    dm_storage *stor;
    bool stor_done;
    dm_capacity capacity; // fake card test
    dm_readtest readtest; // Read Test
    dm_gamecard gamecard; // Game Card Test
    dm_bench bench;
    bool bench_done;
    dm_battery batt;
    dm_battery_run run; // the last Battery Test, from its log on the card
    dm_touch_results touch;
    dm_rtc_sample rtc_a, rtc_b;
    bool rtc_done;
    dm_scan scan;
    bool scan_done;
    dm_net_result net;
    bool net_done;
    int64_t net_unix;
    uint64_t net_unix_at_us;
    dm_memtest_result mem_main;
    bool mem_done;
    char report_path[DM_PATH_MAX];
    bool report_written;
    dm_clockacc clockacc;
    dm_audioloop aloop;
    dm_hinge hinge;
    dm_junkscan junk; // files from a Mac (card check)
    int led_result; // power LED test: 0 not run, 1 it did what it should, 2 it did not
    bool quick_stopped; // the user stopped the last Quick Check: some checks were not done
    enum { DOTS_NONE, DOTS_SEEN, DOTS_GONE } dots; // display test: stuck or dark dots on a screen, until the pixel fixer helped
    dm_section repairs;   // what Repair Mode did this session (also in the report)

    // settings and diagnostics
    dm_settings set;      // DSMedic/settings.ini
    uint32_t result_gen;  // goes up whenever a check or a repair adds results
    uint32_t session;     // random, new at every start (groups this session's uploads)
    uint32_t diag_seq;    // reports made this session
    char err[DM_ERRORS_MAX][96]; // last errors (ring buffer)
    uint32_t err_t[DM_ERRORS_MAX]; // seconds since start
    uint32_t nerr;        // errors logged since start
    // identity (DSi): read once from the NAND, also without the NAND check
    bool ident_done;
    char ident_serial[13];
    dm_board_info board; // motherboard revision and exact model
    char ident_sysver[16];
    char ident_made[11]; // when this DSi was made: see dm_nand.made
    int ident_region; // -1 unknown
    bool ident_settings; // a DSi's own settings were read from the NAND:
    uint8_t ident_language, ident_color;
} dm_app;

extern dm_app A;

// Whether what only a DSi has (NAND, cameras) can be checked: in DSi mode, by
// a build that has it. In the Flashcart build this is never the case, so the
// compiler leaves the code out.
static inline bool app_dsi(void)
{
    return !DM_DS_ONLY && A.hw.dsi_mode;
}

// ---- ui/theme.c: colour themes ------------------------------------------------------------------
// The firmware's 512 bytes of user settings, before the console is identified.
bool app_early_settings(uint8_t us[0x200]);
// Sets the colours from A.set.theme ("console" follows the console's favourite colour).
void theme_apply(void);
// "Console colour (Blue)", "Green", ...
void theme_label(char *out, size_t len);
// Settings > Colours: the themes, each shown at once.
void theme_menu(void);

// ==== tabs/ ======================================================================================

void start_screen(void); // tabs.c. Returns when the user leaves DS Medic (A.leave)
// Each tab is a screen of its own. It returns the tab that the user goes to next; when they leave, A.leave is set.
page_tab check_tab(void);
page_tab tests_tab(void);
page_tab fix_tab(void);
page_tab info_tab(void);
page_tab more_tab(void);
// What a tab does with the keys that work on every one of them. True: *next is the tab to go to.
bool tab_change(page_tab open, page_tab *next);

// Opens a screen from a menu. When it added results: "Upload info?", where key names the action in the report. key
// NULL: it adds none, or asks by itself.
void menu_open(void (*open)(void), const char *key);
void after_action(uint32_t gen, const char *key); // its second half. gen: what A.result_gen was before

// ==== menus/ =====================================================================================

void about_menu(void); // about.c
void settings_menu(void);
const char *thorough_about(void); // what the thorough checks do on this console

// ---- menus/language_menu.c: the language of the texts (src/core/common/lang.h) -------------------------
// Uses the language from A.set.language ("console" follows the console's settings).
void lang_apply(void);
// "Console (Deutsch)", "Deutsch", ...
void lang_label(char *out, size_t len);
// Settings > Language.
void lang_menu(void);

// ---- menus/changelog.c --------------------------------------------------------------------------
void changelog_screen(void);
// After an update: a short "What's new" (once per version).
void whats_new_startup(void);

// ==== checks/ ====================================================================================

// ---- checks/identify.c: which console is this? --------------------------------------------------
void app_identify(void);
// Reads the DSi serial number, region and System Menu version once.
void app_identity(void);
void app_board_update(void); // refines the model name from the serial and board clues
bool app_on_dsi_sd(void);    // running from the DSi's own SD card slot
// Why the card or this start can't do something ("... Use a supported card: ..."); false when it can.
bool app_cannot(dm_fc_need need, char *why, size_t len);
// Switches privacy mode. Results that hold serial numbers, addresses or
// network names are made again, so none stays visible (or hidden).
void app_privacy(bool on);

// ---- checks/checks.c, check_nand.c, check_card.c: checks that run by themselves -----------------
dm_section *sec_begin(sec_id id); // clears the section and starts its timer
void sec_end(dm_section *s);      // sec_finish + run time
// Writes a section again from the same result (after the privacy mode was switched).
void sec_again(sec_id id, void (*lines)(dm_section *s));
// Each of them leaves a result, and returns false when the user stopped it. deep: takes longer and looks closer.
bool run_firmware(bool deep);
bool run_nand(bool deep);
bool run_storage(bool deep);
bool run_speed(bool deep);
bool run_power(bool deep);
bool run_clock(bool deep);
bool run_memory(bool deep); // check_memory.c
// The memory test alone, inside a work screen: tells what came out for each memory (r is NULL when there was no room).
// all: all of the free main RAM instead of 1 MB. false: the user stopped it.
typedef void (*memory_tell)(void *ctx, const char *name, const dm_memtest_result *r);
bool memory_ask(bool all, memory_tell tell, void *ctx);
bool run_chips(bool deep); // check_chips.c
bool chips_ask(dm_chip_results *r); // the questions alone, inside a work screen. false: the user stopped it
bool run_setup(bool deep);
bool run_slots(bool deep);
void run_nand_after_repair(void); // the files again. The blocks only when some were bad
void nand_page(void); // the NAND page of System Info, from the last check
void run_blocks(void); // checks/check_blocks.c, the second part of run_nand()
extern const view_extra blocks_button; // opens the map of the blocks from the result
void storage_again(void); // only writes its section again: the fake card test has a result
dm_target card_target(void); // what the card is set up for
int app_build_year(void); // the year this DS Medic was made
bool app_rtc_sample(dm_rtc_sample *o); // reads the RTC (t_us: when)
bool app_rtc_time(dm_rtc_sample *o);   // the date and time only: quicker (no status registers)

// ---- checks/health_check.c: many checks in one go, and the report file --------------------------
void quick_check(void);
int quick_check_run(int *ids); // runs its checks; returns how many ran (A.quick_stopped: not all)
void full_checkup(void); // the same, and then every test that needs the user
void full_report(void);
bool write_report(void);

// ---- checks/results.c: the list of results ------------------------------------------------------
dm_counts app_counts(void); // how the checks done so far ended
uint16_t counts_color(const dm_counts *c);
// The check with the worst result among secs (SEC_BIT), -1 when none of them ran.
int app_worst(uint32_t secs);
// deep: how thorough their checks were, for "Run again".
void results_screen(const int *ids, int n, const char *title, bool deep);
void results_all(void); // everything that was checked since the start
void view_check(int sec); // the page of one result, with "Run again"
// The worst problem in a result, in a few words. False: it has none.
bool problem_words(const dm_section *s, char *out, size_t len);

// ---- checks/sysinfo.c: System Info --------------------------------------------------------------
void sysinfo_screen(int page); // opens it at A.info[page]
void build_sysinfo(void);
void info_name(int page); // gives A.info[page] its id and title
typedef struct
{
    const char *id, *title;
    const char *about; // for the top screen
} info_page;
extern const info_page info_pages[INFO_COUNT];

// ---- checks/card_files.c: the card's files, for the checks in src/core --------------------------
const dm_vfs *card_files(void); // NULL: there is no card
void card_files_close(void);    // after listing a folder
// Whether a folder entry is a folder; full is its whole path.
struct dirent;
bool app_entry_is_dir(const char *full, const struct dirent *e);

// ---- checks/junk_files.c: files that a Mac leaves on a card -------------------------------------
// Card check: looks for them and reports them in s.
void junk_scan(dm_section *s, uint32_t cluster_bytes);
int junk_count(void); // found by the last scan
// Repair: moves them to DSMedic/Junk (where = that folder). Returns how many
// moved (-1: the folder could not be made); *failed counts the rest.
int junk_move(int *failed, char *where, size_t wlen);

// ---- checks/health_history.c: history.csv on the card (an unlocked feature) ---------------------
void history_add(const char *check); // after a complete check: keeps how each part did
void history_screen(void);

// ==== tests/ =====================================================================================

// Those with a result. They return false when the user stopped them before there was one.
bool test_buttons(bool deep);    // buttons.c
bool test_touch(bool deep);      // touch.c: the next three, one after the other
void touch_accuracy(void);
void touch_steady(void);
void touch_paint(void);
void touch_live(void);
bool test_display(bool deep);    // display.c
bool test_hinge(bool deep);      // hinge.c
bool test_audio(bool deep);      // audio.c
bool test_loop(bool deep);       // speaker_mic.c
bool test_cameras(bool deep);    // cameras.c
bool test_wifi_scan(bool deep);  // wifi_scan.c
void wifi_scan_again(void);      //   its result again, for the privacy mode
bool test_network(bool deep);    // network_test.c
void net_results_again(void);    //   its result again, for the privacy mode
bool test_drift(bool deep);      // clock_accuracy.c
bool test_stress(bool deep);    // stress.c
// Tools, which do everything by themselves
void battery_test(void);         // battery.c: how long a full battery lasts
void battery_load_log(void);     //   the last test's log, when DS Medic starts
bool power_led_can(void);        // power_led.c: whether this console's power light can be changed
void power_led_test(void);
void screen_lab(void);           // screen_lab.c
void sound_lab(void);            // sound_lab.c
void live_monitor(void);         // live_monitor.c
void fake_card_test(void);       // fake_card.c
void game_card_test(void);       // game_card.c (an unlocked feature)
void file_check(void);           // file_check.c: the checksums of a file (an unlocked feature)
void read_test(void);            // read_test.c: can the whole card be read? (an unlocked feature)
void card_space(void);           // card_space.c: what fills the card (an unlocked feature)
void signal_meter(void);         // signal_meter.c: one network's signal, live (an unlocked feature)

// ==== repair/ ====================================================================================

// ---- repair/repairmode.c: Repair Mode -----------------------------------------------------------
void repair_mode(void); // the list of problems as a page of its own, from a result. The Fix tab has the same list
// Problems from the last checks: *fixes have a repair, *tips have advice only.
void repair_counts(int *fixes, int *tips);
// After a check run: offers Repair Mode when something can be repaired.
void repair_offer(void);

// ---- repair/experimental.c: the switch for the experimental tools --------------------------------
bool experimental_on(void);     // repairs of the NAND, the card's file system and the firmware chip can be used
void experimental_switch(void); // Settings > Experimental tools: warns first
bool nand_here(void);           // this start can reach a DSi's NAND
bool nand_tools_on(void);       // and the tools that write to it are turned on
// Before anything writes to the NAND: enough battery or the charger, and a
// NAND backup that was checked. Says something only when one is missing.
bool nand_guard(void);

// ---- repair/repair_io.c: undo journal, logs, backups --------------------------------------------
bool repair_path(const char *name, char *out, size_t len); // DSMedic/<name> on the card
void bootguard_startup(void); // repair/bootguard.c: puts TWiLight Menu++'s settings back after a stopped repair
// Adds a line to the Repair Mode report section and DSMedic/repair_log.txt.
void repair_log(dm_status st, const char *fmt, ...) DM_PRINTF(2, 3);
// An interrupted repair (journal left WRITING) is undone here. Returns true
// when no interrupted repair is left.
bool repair_resume(bool at_start);
void repair_startup_check(void);
// "2026-12-21 10:04", or "(clock not set)"
void app_now_string(char *out, size_t len);

// ---- repair/pixelfix.c --------------------------------------------------------------------------
// Stuck Pixel Fixer. true = the user says the stuck pixel is gone.
bool pixel_fixer(void);

// ==== settings_file.c ============================================================================

void app_settings_load(void);
bool app_settings_save(void);
// Small files on the card: the first len-1 bytes as a text; a whole file or none.
bool app_read_text(const char *path, char *buf, size_t len);
bool app_write_file(const char *path, const void *data, size_t n);

// ==== online/ ====================================================================================

// ---- online/diag_*.c: diagnostics reports -------------------------------------------------------
// Notes an error for the diagnostics report (the last 16 are kept).
void app_error(const char *fmt, ...) DM_PRINTF(1, 2);
// First start: the diagnostics question. After an update from a DS Medic that
// had no server: once, where reports go now. Else nothing.
void diag_startup(void);
// After a menu action that added results: "Upload info?", once after each start. key names the action.
void diag_after_test(const char *key);
// "Send device diagnostics info?", the button on the first tab.
void diag_menu(void);
// Settings > Diagnostics: on or off, where the data goes, "Delete my data".
void diag_settings_menu(void);
// What proves to the server that something is from this console and card
// (seal.h). old_id: the device ID that DS Medic 1.2.0 used, or NULL.
void app_device_token(uint8_t token[32], char old_id[20]);
// Summary of the results as a QR code on the top screen.
void diag_share_qr(void);
// The user's own text with private parts hidden (names, network names,
// addresses, serial numbers), as in diagnostics reports.
void app_scrub(const char *in, char *out, size_t len);

// ---- online/wifi.c: the Wi-Fi connection, and requests that are tried again ---------------------
// Connects with the saved Wi-Fi settings, showing progress on the work screen.
// 0 = connected, with an address; -1 = failed (err says why); -2 = cancelled
// with B. End it with app_wifi_off(), also when it failed.
int app_wifi_connect(char *err, size_t len);
void app_wifi_off(void);
// Leaves the connection up while the user is asked something, for the
// app_wifi_connect() after it. app_wifi_idle(), called while the question
// waits, ends it after a minute or when the lid is closed.
void app_wifi_keep(void);
void app_wifi_idle(void);
uint32_t app_wifi_nth(void); // how many connections were made since the start
typedef enum
{
    AGAIN_NEVER,    // one try has to do
    AGAIN_UNSENT,   // again when it did not go out
    AGAIN_ALWAYS,   // also when no answer came: a question, which changes nothing
} app_again;
// plat_net_stream() to the server, with the network up. When it fails, it is
// tried again after a second, and once more over a new connection. Returns the
// bytes received; less than 0 when there was no answer (why says so).
int32_t app_exchange(const dm_url *u, const char *head, const void *body, uint32_t n, app_again again,
                     plat_sink_fn sink, void *ctx, char *why, size_t wl);
// Before something is asked again: says so and waits a second. false = cancelled with B.
bool app_try_again(void);

// ---- online/server.c: the DS Medic server and random numbers ------------------------------------
#define DM_USER_AGENT "DSMedic/" DM_VERSION_FULL " (Nintendo DS)"
typedef struct
{
    char host[64];
    bool sealed; // everything sent to it is encrypted (core/online/seal.h)
    bool own;    // the user's own: server= in DSMedic/settings.ini
} app_server_info;
// The server this copy talks to. False when there is none it can use; why
// then says so, in a sentence.
bool app_server(app_server_info *s, char *why, size_t len);
// Where data goes, to follow "it goes": "encrypted to the DS Medic server".
// False, with the same sentence as app_server(), when there is no server.
bool app_server_where(char *out, size_t len);
// One request to it, with the network up: op is "upload", "feedback",
// "forget" or "get <list>.txt", body what goes with it (or NULL). Returns the
// answer's text (up to max bytes, NUL-terminated; free it) with the server's
// status, or NULL and status 0 when no answer of the server arrived. Unless
// the status is 200, why says what went wrong, without a final period.
char *app_server_call(const char *op, const void *body, size_t n, size_t max, size_t *len, int *status, char *why,
                      size_t wl);
// The same, trying again as the caller wants it to, and with nothing asked along.
char *app_server_ask(const char *op, const void *body, size_t n, size_t max, app_again tries, size_t *len,
                     int *status, char *why, size_t wl);
// The address of a file on it ("tools/x.nds"), which DS Medic checks against
// a list from app_server_call().
bool app_server_url(const char *name, dm_url *u);
// The public key that shows what the DS Medic server has signed (core/online/unlock.h). False for a server of the
// user's own, which cannot unlock anything.
bool app_server_sign_key(uint8_t key[32]);
// Adds something nobody can predict (key presses, delays; the time is added
// by itself) to the pool that random numbers come from.
void app_entropy(const void *p, size_t n);
void app_random(void *out, size_t n);

// ---- online/unlocked_features.c: features that are unlocked for this console --------------------
// Whether the user can use a feature that not everybody has yet.
bool unlocked(dm_feature f);
void unlock_load(void);    // from the card, once it is known which console this is
void unlock_startup(void); // after the questions of the first start
// Who this console is, for what the server answers to it alone ("hello" and
// "get update.txt"). Returns the length, 0 when that is not to be said.
size_t unlock_hello(char *out, size_t len);
// The server has answered op: asks it what is unlocked, once in each connection.
void unlock_along(const char *op);
// Whether the server has blocked this console, before op is sent. If it had, it is asked again. True: why says so.
bool unlock_blocked(const char *op, char *why, size_t wl);
// Says what was unlocked or taken away, and shows the server's message. False:
// there was nothing to say.
bool unlock_tell(void);
bool unlock_is_tester(void); // this console is on the server's list of testers
void unlock_menu(void);      // Settings > Unlocked features

// ---- online/ask_tester.c ------------------------------------------------------------------------
void tester_ask(void);          // Settings > Ask to be a tester
void tester_answer(void);       // the server asked something about the request (unlock_tell)
const char *tester_state(void); // for its line there: "sent", ... or NULL

// ---- online/send_feedback.c ---------------------------------------------------------------------
void feedback_menu(void);

// ---- online/tools_menu.c, update_menu.c, builds.c: files from the DS Medic server ---------------
void tools_menu(void);
// More > Updates: the branches Main, Beta and Tester. Asks the DS Medic server
// for the newest version there and puts it over this copy after checking it;
// with no server, a QR code opens the releases page on a phone.
void update_menu(void);
// The server has answered op: asks it along whether there is a newer DS Medic, once after each start.
void update_along(const char *op);
// "Update available", when it found one that the user was not asked about yet.
void update_offer(void);
// The newer version that it found, or NULL.
const char *update_found(void);
// The build of DS Medic that does more than this one here ("twl", "dspico"),
// and its name. NULL: there is none. Only the Flashcart build has one, on a
// DSpico, in DSi mode or on the console's own SD card.
const char *build_better(const char **name);
// Gets another build from the server, in this copy's place. A.leave is set
// when it is there and the user wants to start it.
void build_get(const char *edition, const char *name);
// Tells the DS Medic server that an update to this version was installed, if
// it does not know yet, for its download counter. For right after the user
// had it asked for something, with the network still up.
void update_tell_late(void);
// Repair Mode: new copies of the files these result lines say are missing or
// damaged. Returns how many are now right, -1 when nothing could be tried;
// res says what happened to each.
int tools_fix_files(const char *const *lines, int nlines, int *failed, char *res, size_t rl);

// ---- online/help_list.c: the list of tips behind Repair Mode ------------------------------------
// The best tip for a result line of check sec (-1 = any), NULL if none.
const dm_fix *fixes_for(int sec, dm_status st, const char *line);
// Which lists are in use, for the "Check online for fixes" screen.
void fixes_describe(char *out, size_t len);
// "Check online for fixes": downloads <server>fixes.txt. true = a new list is in use.
bool fixes_online(void);

#endif // DM_APP_H
