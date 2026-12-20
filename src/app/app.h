// DS Medic - application state and screens.
// SPDX-License-Identifier: MIT
#ifndef DM_APP_H
#define DM_APP_H

#include "carts.h"
#include "clock.h"
#include "console.h"
#include "dm_common.h"
#include "dsinand.h"
#include "firmware.h"
#include "iotests.h"
#include "memtest.h"
#include "net.h"
#include "plat.h"
#include "power.h"
#include "report.h"
#include "reportfile.h"
#include "storage.h"
#include "touch.h"
#include "ui.h"

// Paths on the card ("sd:/DSMedic/..." on the console, longer in the simulator).
#define DM_PATH_MAX 256

#ifdef DM_EDITION_PICO
#define DM_EDITION_NAME "DSpico Edition"
#define DM_EDITION_SHORT "DSpico"
#else
#define DM_EDITION_NAME "TWiLight Menu++ Edition"
#define DM_EDITION_SHORT "TWiLight"
#endif

#ifndef DM_SDK_VERSION
#define DM_SDK_VERSION "BlocksDS"
#endif

// Scored health modules
typedef enum
{
    SEC_NAND = 0,
    SEC_FIRMWARE,
    SEC_STORAGE,
    SEC_SPEED,
    SEC_POWER,
    SEC_CLOCK,
    SEC_MEMORY,
    SEC_TOUCH,
    SEC_INPUT,
    SEC_DISPLAY,
    SEC_AUDIO,
    SEC_CAMERA,
    SEC_WIFI,
    SEC_NETWORK,
    SEC_SETUP,
    SEC_SLOTS,
    SEC_COUNT
} sec_id;

// System Info pages (unscored)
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
    dm_console con;
    bool basic;      // stripped-down health check (DS mode)
    bool privacy;    // mask identifiers in the report
    bool thorough;   // chkdsk / hashes of every title in the full report
    bool hash_dsiware;
    uint64_t boot_us;

    dm_section sec[SEC_COUNT];
    dm_section info[INFO_COUNT];
    bool info_built;

    // cached analysis results
    dm_nand *nand;
    bool nand_done;
    uint8_t nand_raw0[512];
    dm_storage *stor;
    bool stor_done;
    dm_bench bench;
    bool bench_done;
    dm_battlog *blog;
    bool blog_loaded;
    dm_batt_health bh;
    dm_battery batt;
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
    int led_result; // power LED test: 0 not run, 1 ok, 2 failed
} dm_app;

extern dm_app A;

// ---- app_ui.c: shared drawing and dialogs --------------------------------------
void top_header(void);
void top_identity(int y);
void bot_title(const char *title, const char *right);
void bot_footer(const char *hint);
void bot_button(int x, int y, int w, int h, const char *label, bool hot);
bool hit(int x, int y, int w, int h); // touch began inside the rectangle
void wait_release(void);
void work_begin(const char *title, const char *what);
bool work_tick(int pct, const char *what); // false = cancelled with B
bool work_progress_cb(void *ctx, int pct, const char *what);
void work_end(void);
void msg_box(const char *title, const char *text);
bool ask_yes_no(const char *title, const char *text, const char *yes, const char *no);
int ask_choice3(const char *title, const char *text, const char *a, const char *y, const char *b);
void draw_score_panel(int scr, int x, int y, int w, int score, const char *caption);
int app_overall(int *fails);

// Generic list menu (bottom screen) with a description of the highlighted
// item on the top screen.
typedef struct
{
    const char *label;
    const char *desc; // top screen text
    int sec;          // section whose last result is shown, -1 = none
    bool disabled;    // shown dimmed; choosing it shows 'why'
    const char *why;
} menu_item;
// Returns the chosen index or -1 (B). *sel keeps the cursor between calls.
// draw_top(idx) may replace the default top screen (NULL = default).
int menu_pick(const char *title, const menu_item *items, int n, int *sel, void (*draw_top)(int idx));
void top_describe(const char *label, const char *desc, int sec);
const char *sec_short_status(const dm_section *s, char *buf, size_t len);
bool app_on_dsi_sd(void); // running from the DSi's own SD card slot

// ---- view.c: result viewer -------------------------------------------------------
// Shows one or more sections (L/R switch tabs). Returns when B is pressed.
// rerun(i) is called when the user chooses "Run again" (may be NULL).
void view_sections(dm_section *const *secs, int n, int start, void (*rerun)(int idx));
void view_section(dm_section *s, void (*rerun)(int idx));

// ---- checks.c: automatic modules ---------------------------------------------------
dm_section *sec_begin(sec_id id); // clears the section and starts its timer
void sec_end(dm_section *s);      // sec_finish + run time
void app_identify(void);
void run_firmware(void);
bool run_nand(bool thorough);
bool run_storage(bool chkdsk);
bool run_speed(void);
void run_power(void);
bool run_clock(void);
bool run_memory(bool thorough);
void run_setup(void);
void run_slots(void);
void build_sysinfo(void);
void quick_check(void);
void full_report(void);
bool write_report(bool interactive);
void results_screen(const int *ids, int n, const char *title);

// ---- tests_io.c / tests_touch.c: interactive tests ----------------------------------
void test_buttons(void);
void test_touch_menu(void);
void test_display(void);
void test_audio(void);
void test_cameras(void);
void battery_runtime_test(void);
void battery_load_log(void);
void power_menu(void);

// ---- netui.c ----------------------------------------------------------------
void test_wifi_scan(void);
void test_network(void);

// ---- sysinfo.c ----------------------------------------------------------------
void sysinfo_screen(void);

#endif // DM_APP_H
