// DS Medic - evaluation of the interactive hardware tests: buttons and lid
// switch, microphone and cameras.
// SPDX-License-Identifier: MIT
#ifndef DM_IOTESTS_H
#define DM_IOTESTS_H

#include "dm_common.h"
#include "report.h"

// ---- buttons ---------------------------------------------------------------
// Button i is bit i of the key state (libnds layout).
enum
{
    DM_BTN_A = 0,
    DM_BTN_B,
    DM_BTN_SELECT,
    DM_BTN_START,
    DM_BTN_RIGHT,
    DM_BTN_LEFT,
    DM_BTN_UP,
    DM_BTN_DOWN,
    DM_BTN_R,
    DM_BTN_L,
    DM_BTN_X,
    DM_BTN_Y,
    DM_BTN_COUNT
};
#define DM_BTN_LID_BIT 13
// A new contact this soon after a release is switch bounce, not a finger:
// nobody can lift and press a button again within 25 ms.
#define DM_CHATTER_US 25000u
// Shorter gaps are contact noise that no game can see (ignored).
#define DM_BOUNCE_MIN_US 3000u
// Held longer than this without being pressed during the test = stuck.
#define DM_STUCK_MS 15000u

typedef struct
{
    uint16_t presses; // genuine presses
    uint16_t chatter; // bounces (re-contact right after a release)
    bool down;
    bool seen;     // pressed at least once (after the test started)
    bool released; // released after a press
    bool held_at_start;
    uint32_t last_release_us;
    uint32_t press_start_us;
    uint32_t longest_hold_ms;
    uint32_t shortest_gap_us; // shortest release->press gap, 0 = none yet
} dm_btn_stat;

typedef struct
{
    dm_btn_stat b[DM_BTN_COUNT];
    uint32_t state;
    uint32_t t_start_us, t_last_us;
    uint32_t samples;
    uint16_t opposite_lr, opposite_ud; // impossible D-pad combinations
    bool lid_closed;
    bool lid_closed_at_start;
    uint16_t lid_closes; // close+open cycles
} dm_btn_test;

void dm_btn_init(dm_btn_test *t, uint32_t state, uint32_t now_us);
// state: key bits; valid: which bits of 'state' this sample measured (fast
// ARM9 register samples only see A/B/SELECT/START/D-pad/R/L).
void dm_btn_feed(dm_btn_test *t, uint32_t state, uint32_t valid, uint32_t now_us);
int dm_btn_tested(const dm_btn_test *t); // buttons pressed and released
const char *dm_btn_name(int i);
// user_pressed_missing: the user said they pressed the buttons that never
// registered (so those are dead rather than untested).
void dm_btn_report(const dm_btn_test *t, bool user_pressed_missing, bool lid_tested, dm_section *s);

// ---- microphone --------------------------------------------------------------
typedef struct
{
    bool started;    // capture worked
    int quiet_rms, quiet_peak; // ambient (user silent)
    int loud_rms, loud_peak;   // user blowing / speaking
    int readings;
} dm_mic_result;

void dm_mic_report(const dm_mic_result *m, dm_section *s);
// 20*log10(num/den) in tenths of a dB (integer only), den > 0.
int dm_db20_10(uint32_t num, uint32_t den);

// ---- cameras -------------------------------------------------------------------
typedef struct
{
    bool tested;
    bool present;   // the camera answered its init/select
    int frames;     // complete frames received
    uint32_t ms;    // time window for 'frames'
    int mean_luma;  // 0..255 of the last frame
    int sd_luma;    // standard deviation (contrast)
    int min_luma, max_luma;
    int dead_lines; // rows that are entirely black in an otherwise lit frame
    int user_ok;    // 1 looked right, 0 looked wrong, -1 not asked
} dm_cam_result;

void dm_cam_frame_stats(const uint16_t *px, int w, int h, dm_cam_result *r);
void dm_cam_report(const dm_cam_result *inner, const dm_cam_result *outer, dm_section *s);

#endif // DM_IOTESTS_H
