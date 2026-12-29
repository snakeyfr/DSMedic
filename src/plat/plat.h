// DS Medic - what the app needs from the hardware. There are two of each of
// these functions:
//
//   ds/    on the console, with the DS libraries (libnds, DSWiFi)
//   sim/   in the simulator, a made-up console on a PC with a script as its
//          user, so that the whole app can be tested there
// SPDX-License-Identifier: MIT
#ifndef DM_PLAT_H
#define DM_PLAT_H

#include "carts.h"
#include "chiptest.h"
#include "dm_common.h"
#include "hwinfo.h"
#include "net.h"

// Key bits (same layout as libnds)
#define K_A (1u << 0)
#define K_B (1u << 1)
#define K_SELECT (1u << 2)
#define K_START (1u << 3)
#define K_RIGHT (1u << 4)
#define K_LEFT (1u << 5)
#define K_UP (1u << 6)
#define K_DOWN (1u << 7)
#define K_R (1u << 8)
#define K_L (1u << 9)
#define K_X (1u << 10)
#define K_Y (1u << 11)
#define K_TOUCH (1u << 12)
#define K_LID (1u << 13)
#define K_ALL_BUTTONS 0x0FFFu

typedef struct
{
    uint32_t held, down, up, repeat;
    bool touching;
    int16_t px, py;     // calibrated pixel position
    uint16_t rawx, rawy; // ADC values
    uint16_t z1, z2;     // pressure (DS-mode TSC only)
} plat_input;

// ---- lifecycle ----------------------------------------------------------
void plat_init(int argc, char **argv);
// Waits for the next frame, copies dirty framebuffers, reads input.
void plat_frame(void);
const plat_input *plat_in(void);
uint32_t plat_frames(void);
// Samples the ARM9 key register (A B SELECT START D-pad R L) continuously
// until just before the next frame and records every change with its time,
// so switch bounce shorter than a frame can be seen. Returns the count.
int plat_keys_burst(uint16_t *state, uint32_t *t_us, int max);
bool plat_b_held(void); // whether B is down right now, without waiting for a frame
// Current backlight level 1..5 (libnds scale), or -1 when unknown.
int plat_backlight_get(void);
bool plat_quit_requested(void); // DSi power button
void plat_exit(void);

// ---- hardware -------------------------------------------------------------
void plat_hwinfo(dm_hwinfo *hw);
bool plat_arm7(int cmd, uint32_t arg, dm_arm7_info *out);
bool plat_firmware_read(uint32_t off, void *buf, uint32_t len);
uint8_t plat_battery_raw(void);
bool plat_backlight(int level); // 0..4 (DS Lite) / 1..5 (DSi); false = unsupported
void plat_led(int mode);        // 0 = on, 1 = blink slow, 2 = blink fast
void plat_sleep_allowed(bool allow);
// While something is written that must not be cut off: no sleep, and the DSi's
// POWER button waits until it is over.
void plat_critical(bool on);
uint32_t plat_heap_free(void);

// ---- storage ----------------------------------------------------------------
const char *plat_root(void);    // "sd:/", "fat:/" or "" when no file system
const char *plat_root_name(void);
bool plat_file_hidden(const char *path); // whether a file or folder ("fat:/_pico") has the "Hidden" mark
// The .nds file DS Medic was started from, as a path on plat_root()
// ("/_nds/DSMedic.nds"). false: not known, or on another drive.
bool plat_self_path(char *out, size_t len);
const dm_blockdev *plat_bd_card(void); // device holding plat_root()
const dm_blockdev *plat_bd_nand(void); // decrypted DSi NAND or NULL
bool plat_nand_raw(uint32_t sector, void *buf512);
// For the check for bad blocks, see dm_chip_read_fn: up to 256 raw sectors with one command.
bool plat_nand_chip_read(uint32_t sector, uint32_t count, void *buf, uint32_t *status);
void plat_dldi(dm_dldi_info *d);

// ---- Repair Mode (the only code that writes outside DSMedic/) -------------------
// Writable views of the card and the NAND for the repair engine (NULL when
// not available). The NAND view refuses anything outside its two FAT
// partitions.
const dm_blockdev *plat_bd_card_rw(void);
const dm_blockdev *plat_bd_nand_rw(void);
// Call before the first raw card write of a session (remembers the volume).
bool plat_card_prepare(void);
// After raw card writes: drop cached sectors and make the file system
// driver re-read the volume.
void plat_card_sync(void);
bool plat_card_free(uint64_t *bytes); // free space on plat_root()
// Raw (encrypted) NAND sectors, several at once (NAND backup).
bool plat_nand_raw_read(uint32_t sector, uint32_t count, void *buf);
// no$gba footer for a NAND backup file (DSi mode). Contains the console ID.
bool plat_nand_footer(uint8_t out[64]);
// Firmware write: offset and length multiples of 256 (one flash page).
bool plat_firmware_write(uint32_t off, const void *buf, uint32_t len);
// RTC write, see DM_CMD_RTC_WRITE. out receives the registers read back.
bool plat_rtc_write(const uint8_t data[9], bool reset_first, dm_arm7_info *out);
bool plat_slot2_present(void);
bool plat_slot2_read(uint32_t off, void *buf, uint32_t len);
bool plat_slot1_status(uint16_t *scfg_mc, bool *inserted);
// The game card in a DSi's slot, for a DS Medic that runs from the SD card.
bool plat_slot1_can(const dm_hwinfo *hw);    // false: the loader keeps the slot to itself
void plat_slot1_restart(void);               // off and on again, takes half a second
void plat_slot1_header(uint8_t header[512]); // its title page, as the console reads it first. Only reads
void plat_slot1_end(void);                   // the slot as it was before the first restart

// ---- registers / CPU (System Info) --------------------------------------------------
typedef struct
{
    bool valid;
    uint32_t dispcnt_a, dispcnt_b;
    uint16_t dispstat, vcount;
    uint16_t keyinput, keyxy;
    uint16_t powcnt1, exmemcnt;
    uint8_t vramcnt[9];
    uint8_t wramcnt;
    uint16_t ime;
    uint32_t ie, iflags;
    uint32_t cp15_id, cp15_cache, cp15_tcm, cp15_ctrl;
    uint32_t itcm_reg, dtcm_reg;
    uint32_t sp;
} plat_regs;

void plat_regs_read(plat_regs *r);
// Copy of the header of the running .nds (placed in RAM by the loader).
bool plat_own_header(uint8_t h[0x200]);
int64_t plat_unix_time(void); // system clock (from the RTC), 0 if unknown
const char *plat_wifi_lib_version(void);

// ---- memory test regions -------------------------------------------------------
// Prepares a malloc'ed block for a RAM test: flushes it from the data cache
// and returns an uncached alias, so the test hits the RAM chips.
volatile uint32_t *plat_uncached(void *p, uint32_t len);
// The other memories that are free for a test: video memory that shows nothing
// now, and the unused part of the small ones. NULL: not possible right now.
// *any_width: can be written byte by byte. What was in it is back after the
// unmap.
int plat_memory_count(void);
const char *plat_memory_name(int i);
volatile uint32_t *plat_memory_map(int i, uint32_t *bytes, bool *any_width);
void plat_memory_unmap(int i);

// ---- Chip Test ----------------------------------------------------------------
// Puts the questions of core/tests/chiptest.h to one unit of the main chip.
dm_answers plat_chip_ask(dm_unit unit);
uint32_t plat_frame_ns(void); // how long a frame takes. Measures for a second

// ---- audio --------------------------------------------------------------------
void plat_tone(int freq, int vol, int pan); // freq 0 stops
bool plat_mic_start(void);
// Peak and RMS (0..32767) of the audio captured since the last call.
bool plat_mic_level(int *peak, int *rms);
// The newest piece of sound itself, 16 bits and MIC_RATE times a second. Returns how many samples: 0 when there is
// nothing new.
#define MIC_RATE 16000
int plat_mic_samples(int16_t *out, int max);
void plat_mic_stop(void);

// ---- cameras (DSi mode) --------------------------------------------------------
bool plat_cam_init(void);
bool plat_cam_select(int which); // 0 inner, 1 outer
// Starts/continues a preview transfer into dst (256x192 BGR555). Returns true
// once a complete frame has arrived since the previous call.
bool plat_cam_poll(uint16_t *dst);
void plat_cam_stop(void);

// ---- Wi-Fi / network ------------------------------------------------------------
bool plat_wifi_init(void);
bool plat_wifi_dsi_mode(void); // Atheros (WPA2) driver active
int plat_wifi_wfc_count(void);
void plat_wifi_scan_start(void);
void plat_wifi_off(void); // radio off (scan finished)
void plat_wifi_scan_get(dm_scan *sc);
// Connection state machine (WFC settings). Returns 0 in progress, 1 connected
// and with an IPv4 address, -1 failed.
int plat_net_connect_start(void);
int plat_net_connect_poll(dm_net_result *r);
void plat_net_disconnect(void);
bool plat_net_dns(const char *host, uint8_t ip[4], uint32_t *ms);
// TCP connect test: 1 = port open, 0 = refused (the host answered), -1 = no answer.
int plat_net_tcp(const uint8_t ip[4], uint16_t port, uint32_t timeout_ms, uint32_t *ms);
// HTTP GET; fills buf (NUL terminated, may be truncated) and returns the
// total number of bytes received, or -1.
int32_t plat_net_http(const char *host, const char *path, char *buf, uint32_t buflen, uint32_t timeout_ms,
                      uint32_t *ms_first_byte, uint32_t *ms_total);
// HTTP exchange with host:port (a name or a dotted IPv4 address): sends the
// request head, then body_len bytes of body (body may be NULL), and hands the
// answer to sink() piece by piece as it arrives. While nothing arrives, sink
// gets (NULL, 0) now and then so the screen can update. sink returns false to
// stop, e.g. when the answer is complete. Gives up after idle_ms without
// data. Returns the bytes received, or what went wrong before the first one.
enum
{
    PLAT_NET_NO_ANSWER = -1,     // connected, but nothing came back
    PLAT_NET_NO_CONNECTION = -2, // so nothing was sent
    PLAT_NET_NO_NAME = -3,       // the name has no address (DNS); nothing was sent
};
typedef bool (*plat_sink_fn)(void *ctx, const void *data, uint32_t len);
int32_t plat_net_stream(const char *host, uint16_t port, const char *head, const void *body, uint32_t body_len,
                        plat_sink_fn sink, void *ctx, uint32_t idle_ms);

// ---- simulator hooks -------------------------------------------------------------
typedef enum
{
    PLAT_SERVER_URL,      // the server's address
    PLAT_SERVER_KEY,      // its public key, for what is sent to it
    PLAT_SERVER_SIGN_KEY, // and the one for what it signs
} plat_server_part;
// Called by the app whenever a screen is complete; the simulator can save it.
void plat_snapshot(const char *name);
// A named test fault is switched on (simulator option --fault NAME). Always
// false on the console.
#ifdef DM_SIM
bool plat_sim_fault(const char *name);
// Text that does not fit on the screen or uses a glyph the font lacks
// (reported by the UI, checked by the scenario runner).
void plat_text_issue(const char *kind, int scr, int x, int y, const char *s);
// The text on each screen, saved next to every screenshot.
void plat_text_drawn(int scr, int x, int y, const char *s, int maxchars);
void plat_screen_cleared(int scr);
void plat_area_filled(int scr, int x, int y, int w, int h);
// The server to act as if it were built in (options --builtin-server,
// --builtin-key and --builtin-sign-key). NULL = what is built in.
const char *plat_sim_server(plat_server_part part);
#else
static inline const char *plat_sim_server(plat_server_part part)
{
    (void)part;
    return NULL;
}
static inline bool plat_sim_fault(const char *name)
{
    (void)name;
    return false;
}
#endif

#endif // DM_PLAT_H
