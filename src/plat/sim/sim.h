// DS Medic in the simulator - what the files in this folder share. plat.h says
// what they do for the app. start.c explains the simulator, script.c the
// commands of a script.
// SPDX-License-Identifier: MIT
#ifndef DM_SIM_H
#define DM_SIM_H

#include "plat.h"

#include <stdio.h>

// ---- start.c: the options of this run -----------------------------------------------

typedef enum
{
    P_DSI = 0,
    P_DSI_DSMODE,
    P_DSLITE,
    P_DS,
    P_3DS,
} profile_t;

typedef struct
{
    profile_t prof;
    char script[512];
    char out[512];
    char root[512];
    char sd[512];
    char nand[512];
    char save_nand[512]; // write a NAND backup to this file and stop
    long max_frames;
    int touch_noise;
    int touch_dx, touch_dy;
    int dead_x0, dead_y0, dead_x1, dead_y1; // dead digitizer rectangle
    bool snap_all;
    bool rtc_stopped;
    bool wifi_fail, no_wfc, net_local, net_portal, dhcp_fail;
    bool cam_dead;
    bool mic_dead;
    bool spk_dead_l, spk_dead_r; // --speaker-dead left|right|both: no sound reaches the mic
    long rtc_ppm;                // --rtc-drift PPM: the clock runs this much fast (+) or slow (-)
    int wifi_board;              // --wifi-board N: DSi firmware byte 1FDh (1 DWM-W015, 2 DWM-W024), -1 default
    int main_chip;               // --main-chip N: 1 "CPU TWL", 2 "CPU TWL A", 0 = its ID cannot be read
    int temp10;                  // --temp N: the touch controller measures N/10 degrees C (DS mode)
    long io_us;                  // --io-us N: reading a sector of the NAND or card takes N microseconds
    long cpu_us;                 // --cpu-us N: ...and every look at the time (25)
    bool fw_bad_crc;
    int battery_raw;
    // Repair Mode testing
    bool writable;      // images may be written (the runner passes copies)
    long fail_write;    // the Nth device write fails...
    long fail_write_n;  // ...and the following ones, this many in all (N:K)
    long corrupt_write; // the Nth device write stores wrong data...
    long corrupt_write_n;
    const char *faults[8]; // --fault NAME: named faults inside the app
    int nfaults;
    long cut_power;     // the power fails during the Nth device write
    long power_at;      // the POWER button is pressed before the Nth device write
    bool fail_restore;  // after an injected fault every later write fails
    bool rtc_reset;     // clock lost power: 2000-01-01, 12-hour mode
    bool rtc_invalid;   // clock holds garbage
    bool rtc_write_fail;
    bool fw_bad_copy;   // second user-settings copy corrupt
    bool fw_bad_copies; // both of them
    uint32_t fw_chip;   // the firmware chip's JEDEC ID, 0 = the usual one of the console
    int language;       // number in the firmware's user settings
    bool fw_write_fail;
    long card_free_mb;  // -1 = the real free space of --root
    bool card_locked;   // nothing on the card can be written, made, renamed or removed
    long card_full;     // the card is full after so many KB written to its files (0 = never)
    long fail_read, fail_read_n; // --fail-read N[:K]: the Nth read of a file on the card fails...
    long no_memory, no_memory_n; // --no-memory N[:K]: the app's Nth request for memory fails...
    char slot1[16];      // the game card, see plat_slot1_header()
    long card_lost_mb;   // a fake card: what is written above this is lost (0 = a real card)
    long card_repeat_mb; // a fake card that starts again from the beginning after so much
    long card_bad, card_bad_n; // --card-bad SECTOR:COUNT: these cannot be read
    long nand_bad[60], nand_bad_n[60]; // --nand-bad SECTOR:COUNT, as often as wanted: the same for the NAND
    int nand_bads;
    long nand_shaky;           // --nand-shaky SECTOR: this one cannot be read the first time
    bool wifi_walk;      // the user walks away from the router and comes back
    // the DS Medic server
    const char *builtin_server, *builtin_key, *builtin_sign_key; // as if built into the app
    bool net_real;           // requests go to a real server on this PC
    bool server_fail;        // no answer from the server
    const char *trouble;     // what goes wrong with the first requests, one word for each
    int server_status;       // status of its answers to what is sent (200)
    const char *server_says; // the error text that goes with it
    int server_deleted;      // how many reports it says it deleted
    int server_outer;        // status of an answer that is not from the server itself
    bool server_forged;      // somebody else answers in its place
    bool server_chunked;     // answers come in chunks
    bool server_cut;         // answers stop halfway
    const char *hello_trouble; // --hello-trouble WORD: as --net-trouble, for the questions about unlocked features
    char unlock[100];        // --unlock "history files": what this console may use, "none" = it is not on the
                             // server's list, "" = a server that does not know the question
    const char *unlock_unsigned; // --unlock-unsigned history: this one, too, but outside what the server signs
    char says[400];          // --says "12|Title|Text": a message that comes with it
    char fixes[512];    // file served as .../fixes.txt ("" = 404)
    bool fixes_cut;     // the fixes.txt download stops halfway
    char tools[512];    // data folder: <dir>/tools.txt and <dir>/tools/<file>, as diag_server.py
    char tools_cut[64]; // this file's download stops halfway
    char tools_bad[64]; // one byte of this file arrives changed
    long net_kbps;      // simulated download speed (KB/s of virtual time), 0 = 200
    char dldi_name[48]; // --dldi NAME IO FEATURES: another flashcart's driver
    char dldi_io[5];
    long dldi_features; // -1: the build's default
    bool on_sd;         // --on-sd: a build for flashcarts, started from the DSi's own SD card
    char self[128];     // --self fat:/PATH: where this copy of DS Medic is on the card
} sim_options;
extern sim_options O;

bool prof_dsi_mode(void);         // the console runs DS Medic in DSi mode
void die(const char *fmt, ...);   // for mistakes in the options or the script

// ---- clock.c: virtual time -------------------------------------------------------------

#define FRAME_US 16715ull
extern uint64_t sim_us;       // now
extern uint64_t sim_frame_us; // when the current frame began
void rtc_fill(dm_arm7_info *o); // the clock chip's registers

// ---- script.c: the user, and what they do right now ------------------------------------------

extern plat_input sim_in;
extern uint32_t sim_frames; // since the start
extern int sim_mic_level;
extern bool sim_charger;    // plugged in
extern size_t sim_memory;   // the biggest piece of memory that can be had
void load_script(void);
const char *last_screen(void); // the name of the screen that was shown last

// ---- png.c, pictures.c, results.c ----------------------------------------------------------------

void crc_init(void);
void write_png(const char *path, int w, int h, const uint8_t *rgb);
void save_shot(const char *name);
uint32_t screens_hash(void);
extern uint32_t last_shot_hash;             // of the last picture: the same screens are not saved twice
void finish(int code, const char *why);     // saves the results and ends the program
void sim_note(const char *fmt, ...);        // a line in faults.txt, for the tests (console.c)

// ---- console.c ------------------------------------------------------------------------------------

extern dm_arm7_info sim_a7; // what the ARM7 reports
extern bool sim_awake;      // the lid does not put the console to sleep
void build_profile(void);
void power_button(void);

// ---- images.c, card.c, nand.c: the card and the NAND ------------------------------------------------

typedef struct
{
    FILE *f;
    uint32_t sectors;
} img_t;
extern img_t img_card, img_nand;
extern dm_blockdev bd_card, bd_nand;
void open_images(void);
bool img_read(void *ctx, uint32_t sector, uint32_t count, void *buf);
bool img_write(void *ctx, uint32_t sector, uint32_t count, const void *buf);
extern char card_root[520]; // the folder that is the card, "" without one
bool on_dsi_sd(void);       // the card is in the DSi's own slot, not in a flashcart
void save_nand(void);       // --save-nand: writes a NAND backup and ends the program

// ---- wifi.c ------------------------------------------------------------------------------------------

typedef enum
{
    NET_OFF,
    NET_JOINING,
    NET_ON,
} net_state;
extern net_state sim_net;
void net_log(const char *fmt, ...); // a line in wifi_log.txt
void net_finish(void);              // notes there what was left on at the end

#endif // DM_SIM_H
